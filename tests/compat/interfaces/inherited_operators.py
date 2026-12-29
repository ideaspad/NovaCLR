"""Run real checked operators through remapped contracts in application DLLs."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
METHODS = ("Regular", "Inherited", "Forward", "Unsigned", "Different", "Constant", "Sibling",
           "Together", "Override", "Overflow", "Recovery", "Local")
DOTNET = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
RUNTIME = DOTNET.parent / "shared/Microsoft.NETCore.App/10.0.14"
CORE = RUNTIME / "System.Private.CoreLib.dll"
FACADE = RUNTIME / "System.Runtime.dll"


def run(folder, label, args, expected=0):
    status = subprocess.run(args, cwd=folder, timeout=240, capture_output=True,
                            encoding="utf-8", errors="replace")
    for extension, data in (("log", status.stdout), ("err", status.stderr)):
        (folder / f"{label}.{extension}").write_text(data, encoding="utf-8", newline="\n")
    if status.returncode != expected:
        raise RuntimeError(f"{folder}/{label} exit={status.returncode}\n{status.stdout}\n{status.stderr}")
    return status.stdout.splitlines(), status.stderr.splitlines()


def generate(root):
    compiler = DOTNET.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    runtime = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                  "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    root.mkdir(parents=True)
    options = [DOTNET, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
               "-deterministic+", "-optimize+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    run(root, "family", [*options, "-target:library", "-out:Family.dll", HERE / "inherited_family.cs.in"])
    for name in ("Channel", "Twin"):
        run(root, name, [*options, "-r:Family.dll", "-target:library", "-out:" + name + ".dll",
                         "-define:" + name.upper(), HERE / "inherited_channel.cs.in"])
    run(root, "client", [*options, "-r:Family.dll", "-r:Channel.dll", "-r:Twin=Twin.dll",
                         "-out:Client.dll", HERE / "inherited_client.cs.in", HERE / "inherited_variants.cs.in"])
    (root / "Client.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")
    run(root, "metadata", [DOTNET, "Client.dll", "copies"])
    changed = root / "changed"
    for file in ("Client.dll", "Client.runtimeconfig.json", "Family.dll", "Twin.dll"):
        shutil.copyfile(root / file, changed / file)
    run(changed, "metadata", [DOTNET, "Client.dll", "metadata"])
    for folder in (root, changed):
        run(folder, "reference", [DOTNET, "Client.dll"])


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def reference(folder):
    rows = {}
    lines = (folder / "reference.log").read_text(encoding="utf-8").splitlines()
    for name, row in zip(METHODS, lines, strict=True):
        owner, method, *values = row.split("\t")
        if owner != "Client" or method != name or len(values) != len(INPUTS) or any(
                not -(2**31) <= int(v) < 2**31 for v in values):
            raise ValueError(f"Invalid .NET result {row}")
        rows[name] = row
    return rows


def metadata(folder, changed=False):
    methods = {}
    copies = set()
    for line in (folder / "metadata.log").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if fields[0] == "copy":
            copies.add(fields[1])
            continue
        tag, image, token, name, body, result, last = fields
        if tag != "il" or not token.startswith("06") or (image, token) in methods:
            raise ValueError(f"Invalid MethodDef {line}")
        methods[image, token] = name, bytes.fromhex(body), result, last
    if not changed and copies != {"changed", "rhs", "duplicate", "unrelated", "prefix"}:
        raise ValueError(f"Missing variants {copies}")
    return methods


def check_controls(original, changed, before, after):
    altered = {k for k in METHODS if original[k] != changed[k]}
    if altered != {"Forward", "Unsigned", "Different", "Together", "Override", "Recovery"}:
        raise ValueError(f"Unexpected change of checked results {altered}")
    if (original["Regular"].split("\t")[2:] != original["Forward"].split("\t")[2:] or
            original["Forward"].split("\t")[2:] == original["Sibling"].split("\t")[2:] or
            changed["Forward"].split("\t")[2:] != changed["Sibling"].split("\t")[2:] or
            original["Override"].split("\t")[-2:] != ["-9101", "-9101"] or
            original["Overflow"].split("\t")[-2:] != ["-9103", "-9103"]):
        raise ValueError("Missing independent override, sibling or exception control")
    hits = [key for key, row in before.items() if key[0] == "Channel" and row[0].endswith("::Apply")]
    if len(hits) != 1:
        raise ValueError("Missing adapter")
    key = hits[0]
    if before[key] != before["Twin", key[1]] or {k for k in before if before[k] != after[k]} != {key}:
        raise ValueError("The same-token adapter control is not independent")


GROUPS = {"Together": ("Forward", "Sibling", "Unsigned", "Different", "Constant"),
          "Recovery": ("Overflow", "Override", "Forward", "Sibling"), "Regular": (), "Local": ()}
SDK = "System.Private.CoreLib"


def route(method, changed):
    direct = method == "Inherited"
    fixed = method in ("Constant", "Overflow")
    sibling = method == "Sibling"
    subtract = sibling or (changed and not fixed and not direct)
    explicit = method == "Override" and not subtract
    operator = "Subtraction" if subtract else "Multiply"
    caller = "Direct" if direct else "Fixed" if fixed else "Other" if sibling else "Through"
    path = [("Client", "Client::" + caller)]
    if not direct:
        entry = "Arithmetic.IInteger`2::Execute" if fixed else "Arithmetic.IChannel`3::Apply"
        path.append(("Twin" if sibling else "Channel", entry))
    if not explicit:
        path.append((SDK, "System.Numerics.I" + operator + "Operators`3::op_Checked" + operator))
    receiver = {"Override": "Overridden", "Overflow": "Failing"}.get(method, "Factor")
    result, last = {"Unsigned": ("Delta", "UInt32"), "Different": ("Amount", "Delta")}.get(
        method, ("Amount", "Int32"))
    callback = (receiver, "op_CheckedMultiply" if explicit else "op_" + operator, result, last)
    return path, callback


def verify_trace(work, folder, methods, changed):
    images = {sha(CORE): SDK}
    for name in ("Client", "Channel", "Twin"):
        images[sha(folder / (name + ".dll"))] = name
    if len(images) != 4:
        raise ValueError("Unexpected image alias")
    rows = iter((work / "edges.tsv").read_text().splitlines())
    events = Counter()
    raw = Counter()

    def edge():
        row = next(rows).split("\t")
        if len(row) != 9:
            raise ValueError(f"Invalid audit record {row}")
        events[row[-1]] += 1
        return row

    for method in METHODS:
        for n in INPUTS:
            for slot in GROUPS.get(method, (method,)):
                path, callback = route(slot, changed)
                stack = []
                previous = None
                for index, source in enumerate(path):
                    row = edge()
                    entry, origin, caller, place, operand, target, callee, label, event = row
                    name, code, _, _ = methods[images[origin], caller]
                    actual, _, result, last = methods[images[target], callee]
                    offset = int(place.removeprefix("IL_"), 16)
                    if (entry != "Client::" + method or event != "enter" or source != (images[origin], name) or
                            actual != label or (previous and previous != (origin, caller)) or
                            not operand.startswith("0A") or code[offset:offset + 2] != b"\xfe\x16" or
                            code[offset + 6] != 0x28 or int.from_bytes(
                                code[offset + 7:offset + 11], "little") != int(operand, 16)):
                        raise ValueError(f"Wrong declaring image or original IL {row}")
                    if index + 1 < len(path):
                        if path[index + 1] != (images[target], actual):
                            raise ValueError(f"Unexpected inherited target {row}")
                    else:
                        owner, member = actual.split("::", 1)
                        if (images[target] != "Client" or
                                (owner, member.rsplit(".", 1)[-1], result, last) != callback):
                            raise ValueError(f"Wrong implementation or closed RHS {row}")
                    raw[name, f"IL_{offset + 6:04X}", "28", operand, entry, caller] += 1
                    previous = target, callee
                    stack.append(row[:-1])
                exceptional = slot == "Overflow" or (slot == "Override" and not changed)
                terminal = "unwind" if exceptional and n in INPUTS[-2:] else "return"
                if terminal == "unwind":
                    # The exception originates in the checked multiply in the
                    # application callback, before any foreign frame unwinds.
                    failure = edge()
                    image, token = previous
                    name, code, _, _ = methods[images[image], token]
                    pc = int(failure[3].removeprefix("IL_"), 16)
                    if failure != [entry, image, token, f"IL_{pc:04X}", "00000000", image, token, name, "throw"] or (
                            code[pc] != 0xd8):  # mul.ovf
                        raise ValueError(f"Wrong application exception source {failure}")
                for frame in reversed(stack):
                    if edge() != [*frame, terminal]:
                        raise ValueError(f"Bad unwind or exit {frame}")
    hosts = {key[0] for key in raw}
    observed = Counter(tuple(line.split("\t")) for line in (work / "raw.tsv").read_text().splitlines()
                       if line.split("\t", 1)[0] in hosts and line.split("\t")[2] == "28")
    if next(rows, None) is not None or raw != observed:
        raise ValueError(f"Unexpected extra edge or incorrect raw IL trace {work}")
    return events

REJECT = {
    "prefix": ("Forward", 3, "invalid IL metadata operand", "Channel.dll!Arithmetic.IChannel`3.Apply"),
    "rhs": ("Constant", 3, "missing closed imported parent", "Client.dll!Client.Fixed"),
    "unrelated": ("Forward", 3, "unrelated imported forwarding owner", "Client.dll!Client.Through"),
    "duplicate": ("Forward", 3, "duplicate imported inheritance edge", "Client.dll!Client.Through"),
    "no-family": ("Forward", 5, "dispatch: unresolved constraint assembly", "Client.dll!Client.Forward"),
    "no-channel": ("Forward", 5, "dispatch: unresolved constraint assembly", "Client.dll!Client.Forward"),
    "no-twin": ("Sibling", 5, "dispatch: unresolved constraint assembly", "Client.dll!Client.Sibling"),
    "no-core": ("Forward", 4, "assembly: missing identity", "Client.dll!Client.Through"),
    "no-facade": ("Forward", 4, "assembly: missing identity", "Client.dll!Client.Through"),
}


def command(work, folder, data, reverse=False, control=None):
    work.mkdir(exist_ok=True)
    table = work / "expected.tsv"
    table.write_text("".join(line + "\n" for line in data), encoding="utf-8", newline="\n")
    libraries = {"core": CORE, "facade": FACADE, "family": folder / "Family.dll",
                 "channel": folder / "Channel.dll", "twin": folder / "Twin.dll"}
    if control and control.startswith("no-"):
        del libraries[control[3:]]
    elif control:
        libraries["channel"] = work / "Channel.dll"
    ordered = list(libraries.values())
    if reverse:
        ordered.reverse()
    return [*[arg for lib in ordered for arg in ("--load", lib)], folder / "Client.dll", table]


def verify(root, native, audit):
    altered = root / "changed"
    before, after = metadata(root), metadata(altered, True)
    original, changed = reference(root), reference(altered)
    check_controls(original, changed, before, after)
    files = [CORE, FACADE, root / "Family.dll", root / "Channel.dll", root / "Twin.dll",
             root / "Client.dll", altered / "Channel.dll"]
    for path in files:
        print(path.name, sha(path), flush=True)
    if not native:
        return
    count = len(METHODS) * len(INPUTS)
    expected = [f"PASS Client::{name} 5" for name in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={count} exceptions=0")
    events = Counter()
    for name, folder, rows, definitions in (("original", root, original, before),
                                             ("reverse", root, original, before),
                                             ("altered", altered, changed, after)):
        work = root / name
        args = command(work, folder, rows.values(), reverse=name == "reverse")
        if run(work, "native", [native, *args]) != (expected, []):
            raise ValueError(f"Native discrepancy in {work}")
        if audit:
            if run(work, "audit", [audit, *args, work / "raw.tsv", work / "edges.tsv"]) != (expected, []):
                raise ValueError(f"Audit discrepancy in {work}")
            events += verify_trace(work, folder, definitions, folder == altered)
    for name, (entry, status, reason, site) in REJECT.items():
        work = root / name
        args = command(work, root, (original[entry], original["Local"]), control=name)
        output, errors = run(work, "rejection", [native, *args], expected=1)
        if output != ["PASS Client::Local 5", "NovaCLR priority methods=2 rows=10 exceptions=0"] or len(errors) != 10:
            raise ValueError(f"Missing refusal or post-error control {work}")
        for i, (n, value) in enumerate(zip(INPUTS, original[entry].split("\t")[2:], strict=True)):
            sentinel = 2147483647 if value == "-2147483648" else -2147483648
            message = f"Client::{entry} input={n} expected={value} actual={sentinel} status={status}"
            detail = errors[2 * i + 1]
            point = "IL_0012" if status == 5 else "IL_0002"
            if (errors[2 * i] != message or reason not in detail or point not in detail or f"[{site}]" not in detail):
                raise ValueError(f"Unexpected refusal {work}\n{errors}")
    rejected = len(REJECT) * len(INPUTS)
    print(f"Microsoft={count * 2} NovaCLR={count * 3} audit={count * 3 if audit else 0} "
          f"events={dict(events)} rejections={rejected} recoveries={rejected}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True) if args.native else None
    audit = args.audit.resolve(strict=True) if args.audit else None
    if audit and not native:
        parser.error("--audit requires --native")
    if args.out or args.replay:
        root = (args.out or args.replay).resolve()
        if args.out:
            generate(root)
        verify(root, native, audit)
    elif native:
        with tempfile.TemporaryDirectory(prefix="NovaCLR-inherited-operators-") as temporary:
            root = Path(temporary) / "inputs"
            generate(root)
            verify(root, native, audit)
    else:
        parser.error("provide --native HOST or --out NEW or --replay EXISTING")
