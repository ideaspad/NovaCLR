"""Separate delegate handle creation from metadata calls requiring System.Runtime."""
import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[3] / "tools/compat/bcl_audit"))
from joint_pe import Image, check

SDK = "10.0.403"
FX = "10.0.14"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
MASKS = {"Handles": 23, "Callback": 37, "Metadata": 2, "Open": 1, "Vector": 2}


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def prepare(work, dotnet, sources):
    compiler = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    app = work / "DelegateTokens.dll"
    subprocess.run(["dotnet", compiler, "-nologo", "-nostdlib+", "-noconfig", "-deterministic+",
                    "-langversion:14", "-warnaserror+", "-optimize+", "-debug-", "-target:exe",
                    f"-out:{app}", f"-r:{refs / 'System.Runtime.dll'}", f"-r:{refs / 'System.Console.dll'}",
                    sources / "DelegateTokens.cs"], cwd=work, check=True, timeout=180)
    config = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    app.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": config}), encoding="utf-8")
    rows = subprocess.check_output(["dotnet", "--fx-version", FX, app], cwd=work, timeout=180)
    cases = work / "cases.tsv"
    cases.write_bytes(rows)
    for row, (method, mask) in zip(rows.decode().splitlines(), MASKS.items(), strict=True):
        check(row.split("\t") == ["DelegateTokens", method, *[str(x ^ mask) for x in INPUTS]], row)
    # A valid application PE can have the same simple name as CoreLib.
    # Keep this unsigned assembly isolated from the reference execution.
    folder = work / "application"
    folder.mkdir()
    lookalike = folder / "System.Private.CoreLib.dll"
    source = folder / "Application.cs"
    source.write_text("public sealed class Application { }\n", encoding="utf-8")
    subprocess.run(["dotnet", compiler, "-nologo", "-nostdlib+", "-noconfig", "-langversion:14",
                    "-target:library", f"-out:{lookalike}", f"-r:{refs / 'System.Runtime.dll'}", source],
                   cwd=folder, check=True, timeout=180)
    return app, cases


def wrong_version(source, folder):
    with closing(Image(source, digest(source))) as image:
        if image.assembly == "DelegateTokens":
            rid, = [i for i in range(1, image.counts[35] + 1)
                    if image.string(image.row(35, i)[6]) == "System.Runtime"]
            start, stride, _ = image.tables[35]
            version = start + (rid - 1) * stride
        else:
            check(image.assembly == source.stem and image.version == "10.0.0.0", source)
            version = image.tables[32][0] + 4
    data = source.read_bytes()
    check(data[version] == 10, source)
    folder.mkdir()
    altered = folder / source.name
    altered.write_bytes(data[:version] + b"\x09" + data[version+1:])
    with closing(Image(altered, digest(altered))) as image:
        if image.assembly == "DelegateTokens":
            check(image.row(35, rid)[:4] == (9, 0, 0, 0), altered)
        else:
            check(image.assembly == source.stem and image.version == "9.0.0.0", altered)
    return altered


def exercise(work, app, cases, dotnet, hosts):
    runtime = dotnet / "shared/Microsoft.NETCore.App" / FX
    core, facade = runtime / "System.Private.CoreLib.dll", runtime / "System.Runtime.dll"
    wrong = wrong_version(facade, work / "wrong")
    mismatched = wrong_version(app, work / "mismatched")
    unsigned = work / "application/System.Private.CoreLib.dll"
    with closing(Image(unsigned, digest(unsigned))) as image:
        check(image.assembly == core.stem and not image.row(32, 1)[6], "expected unkeyed application")
    frozen = {file: digest(file) for file in (app, cases, core, facade, wrong, mismatched, unsigned, *hosts)}
    simple = work / "simple.tsv"
    simple.write_bytes(b"".join(cases.read_bytes().splitlines(keepends=True)[:2]))
    missing = "assembly: missing identity"
    core_errors = {"Metadata": (5, 10, missing), "Open": (4, 0, missing), "Vector": (4, 0, missing)}
    version_errors = {name: (4, 0, missing) for name in MASKS}
    bad_reference = {"Handles": (5, 0, "unsupported method, sections or locals"),
                     "Callback": (5, 0, "unsupported IL opcode")}
    with closing(Image(app, digest(app))) as image:
        tokens = {image.method(f"{0x06000000 + i:08X}").name: f"{0x06000000 + i:08X}"
                  for i in range(1, image.counts[6] + 1)}
        body = image.method(tokens["Handles"]).code
        check(all(body[pc] == 0xD0 and body[pc+4] == 0x1B for pc in (0, 11, 22)), "lost delegate tokens")
        check(image.method(tokens["Metadata"]).code[10] == 0x6F, "missing reflection call")
    for label, deps, table, failures in (("bare", (), simple, {}), ("facade", (facade,), simple, {}),
                                         ("core", (core,), cases, core_errors),
                                         ("wrong", (wrong, core), cases, version_errors),
                                         ("unsigned", (unsigned,), cases, version_errors),
                                         ("reference", (core,), simple, bad_reference),
                                         ("both", (core, facade), cases, {}), ("reverse", (facade, core), cases, {})):
        methods = [line.split("\t")[1] for line in table.read_text(encoding="utf-8").splitlines()]
        used = [arg for path in deps for arg in ("--load", path)]
        passed = [f"PASS DelegateTokens::{name} {len(INPUTS)}" for name in methods if name not in failures]
        passed.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
        errors = []
        for method, (status, pc, reason) in failures.items():
            detail = f"  invoke: 0x{tokens[method]} IL_{pc:04X}: {reason} [DelegateTokens.dll!DelegateTokens.{method}]"
            for x in INPUTS:
                errors += [f"DelegateTokens::{method} input={x} expected={x ^ MASKS[method]} "
                           f"actual=-2147483648 status={status}", detail]
        for index, host in enumerate(hosts):
            trace = [work / f"{label}-{suffix}.tsv" for suffix in ("raw", "linked")] if index else []
            caller = mismatched if label == "reference" else app
            result = subprocess.run([host, *used, caller, table, *trace], cwd=work, capture_output=True, timeout=180)
            (work / f"{label}-{index}.out").write_bytes(result.stdout)
            (work / f"{label}-{index}.err").write_bytes(result.stderr)
            check(result.returncode == int(bool(failures)) and result.stdout.decode().splitlines() == passed and
                  result.stderr.decode().splitlines() == errors, (label, host, result.stdout, result.stderr[:300]))
            if len(failures) == len(methods):
                check(all(not f.read_bytes() for f in trace), f"{label} reached a user instruction")
        print(label, len(methods) * len(INPUTS), "rows,", len(errors) // 2, "rejections per host", flush=True)
    check(all(digest(file) == value for file, value in frozen.items()), "input changed during verification")
    if len(hosts) > 1:
        for kind in ("raw", "linked"):
            check(digest(work / f"both-{kind}.tsv") == digest(work / f"reverse-{kind}.tsv"), kind)
        for label in ("bare", "facade", "core"):
            check(not (work / f"{label}-linked.tsv").read_bytes(), label)
        # The successful metadata requests must still enter physical CoreLib IL.
        observed = Counter()
        with closing(Image(core, frozen[core])) as image:
            for line in (work / "both-linked.tsv").read_text(encoding="utf-8").splitlines():
                root, origin, caller, site, member, target, token, method, event = line.split("\t")
                if origin != frozen[app]:
                    continue
                name = root.removeprefix("DelegateTokens::")
                check(name in core_errors and caller == tokens[name] and site == "IL_000A", line)
                check(member.startswith("0A") and target == frozen[core], line)
                check(method == image.method(token).full_name == "System.RuntimeType::GetGenericArguments", line)
                check(image.method(token).ordinary_il(), line)
                observed[name, event] += 1
        check(observed == {(name, event): len(INPUTS) for name in core_errors for event in ("enter", "return")},
              observed)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    chosen = [path.resolve(strict=True) for path in (args.native, args.audit) if path]
    with tempfile.TemporaryDirectory(prefix="delegate-tokens-") as folder:
        root = Path(folder)
        assembly, table = prepare(root, args.dotnet, args.cases.resolve(strict=True))
        exercise(root, assembly, table, args.dotnet, chosen)
