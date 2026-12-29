"""Compare real frames across three DLLs, including rethrow and a fresh throw.

Pass --hosts DIR and optionally --out NEW. Place the three C# inputs beside this file or
use --sources DIR. The checkout supplies tools/compat/bcl_audit/joint_pe.py.
Keep the raw .NET results: JIT locations can refer to the preceding argument
load. NovaCLR's IL cursor must point at the actual throw/call instruction.
"""

import argparse
import csv
from contextlib import ExitStack, closing
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import sys


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
MODULES = ("Origin", "Relay", "Entry")
METHODS = (
    "First", "Target", "Reflected", "Source", "Count", "Owner", "Module", "TargetModule",
    "Same", "Distinct", "Raw0", "Raw1", "Raw2", "Swap", "Narrow", "Fresh", "FreshTarget",
    "TargetAssembly", "TargetQualified", "TargetModuleName", "SameModule", "DistinctOwner",
    "OwnerToken", "FreshCount", "FreshPoint", "Direct", "Twice", "FrameLimit", "FrameOverflow", "Recover",
)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(work, sources, debug):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    flags = [dotnet, csc, "-nologo", "-nostdlib+", "-noconfig", "-warnaserror+", "-langversion:14",
             "-deterministic+", "-optimize-" if debug else "-optimize+",
             *["-r:" + str(path) for path in sorted(refs.glob("*.dll"))]]
    for module in MODULES:
        target = "exe" if module == "Entry" else "library"
        subprocess.run([*flags, "-target:" + target, "-out:" + module + ".dll", sources / (module + ".cs")],
                       cwd=work, check=True, timeout=120)
        flags.append("-r:" + module + ".dll")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "Entry.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    with (work / "oracle.tsv").open("xb") as out, (work / "sdk.log").open("xb") as log:
        subprocess.run([dotnet, "Entry.dll"], cwd=work, check=True, stdout=out, stderr=log, timeout=90)


def tokens(image, owner):
    result = {}
    for rid in range(1, image.counts[6] + 1):
        token = f"06{rid:06X}"
        method = image.method(token)
        if method.owner == owner:
            require(method.name not in result, "ambiguous fixture method")
            result[method.name] = token
    return result


def one(code, pattern):
    # These small fixtures use exactly one matching instruction in the body.
    require(code.count(pattern) == 1, "ambiguous fixture IL " + code.hex())
    return code.index(pattern)


def call_offset(image, method, name, opcode=0x28):
    code = image.method(method).code
    offset = one(code, bytes([opcode]))
    operand = int.from_bytes(code[offset + 1:offset + 5], "little")
    _, ref = image.site(method, f"IL_{offset:04X}", f"{operand:08X}")
    require(ref[0] == name, "unexpected method operand")
    return offset


def evidence(work, images, ids):
    origin, relay, app = images
    leaf, bridge, entry = ids
    require(leaf["First"] == bridge["First"] == entry["First"], "fixture needs colliding MethodDefs")
    lines = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    rows = [line.split("\t") for line in lines]
    require(tuple(row[1] for row in rows) == METHODS and
            all(row[0] == "Entry" and len(row) == 7 for row in rows), "incomplete SDK results")
    expected = {row[1]: list(map(int, row[2:])) for row in rows}
    require(expected["FrameLimit"] == [65536] * 5 and expected["FrameOverflow"] == [65568] * 5,
            "reference recursion depth changed")
    # Keep SDK JIT locations and decoded IL positions as distinct oracles.
    positions = {
        "Raw0": one(origin.method(leaf["First"]).code, b"\x7a"),
        "Raw1": call_offset(relay, bridge["First"], "First"),
        "Raw2": call_offset(app, entry["Raw2"], "First"),
        "FreshPoint": one(relay.method(bridge["Fresh"]).code, b"\x7a"),
    }
    with (work / "locations.tsv").open("w", encoding="ascii") as output:
        output.write("case\tJIT\tIL\n")
        for key, offset in positions.items():
            require(len(set(expected[key])) == 1, "unstable reference offsets")
            output.write(f"{key}\t{expected[key][0]}\t{offset}\n")
    return {key: ([positions[key]] * 5 if key in positions else values) for key, values in expected.items()}


def trace(work, path, images, ids, missing):
    origin, relay, app = images
    leaf, bridge, entry = ids
    if missing:
        require(not path.stat().st_size, "missing dependency executed a linked frame")
        return
    by_hash = {image.sha: image for image in images}
    verbs = {"First": [], "Fresh": [], "Twice": [], "Swap": [], "Narrow": [], "Direct": []}
    with path.open(encoding="utf8", newline="") as stream:
        for row in csv.reader(stream, delimiter="\t"):
            require(len(row) in (8, 9), "bad managed event")
            root = row[0].removeprefix("Entry::")
            if root not in verbs or len(row) == 8:
                continue
            _, source, caller, label, operand, target, token, name, event = row
            if target not in by_hash:
                continue
            module = by_hash[source]
            method = by_hash[target].method(token)
            require(name == method.full_name, "wrong declaration " + name)
            if event in ("throw", "rethrow"):
                op = b"\xfe\x1a" if event == "rethrow" else b"\x7a"
                require(source == target and caller == token and operand == "00000000" and
                        label == f"IL_{one(method.code, op):04X}", "wrong fault " + label)
            else:
                _, ref = module.site(caller, label, operand)
                require(ref[0] == method.name, "wrong callee " + name)
            verbs[root].append((source, caller, target, token, event))

    def chain(name, source):
        method = "First" if name == "Fresh" else name
        enter = (app.sha, entry[source], relay.sha, bridge[name])
        nested = (relay.sha, bridge[name], origin.sha, leaf[method])
        return [(*enter, "enter"), (*nested, "enter"),
                (origin.sha, leaf[method], origin.sha, leaf[method], "throw"),
                (*nested, "unwind"), (relay.sha, bridge[name], relay.sha, bridge[name],
                                     "throw" if name == "Fresh" else "rethrow"), (*enter, "unwind")]

    for name in ("First", "Fresh", "Swap", "Narrow"):
        require(verbs[name] == chain(name, name) * 5, "bad cross-module flow " + name)
    require(verbs["Twice"] == (chain("First", "Again") + chain("Fresh", "Again")) * 5, "nested flow")
    direct = (app.sha, entry["Direct"], origin.sha, leaf["Swap"])
    require(verbs["Direct"] == [(*direct, "enter"), (origin.sha, leaf["Swap"], origin.sha,
                                                     leaf["Swap"], "throw"), (*direct, "unwind")] * 5,
            "direct generic trace")


def exercise(work, hosts, fw, images, ids, expected, audit, missing):
    _, relay, app = images
    _, bridge, entry = ids
    mode = "audit" if audit else "plain"
    host = hosts / ("bcl_audit_host.exe" if audit else "priority_plain.exe")
    prefix = mode + ("-missing" if missing else "-full")
    if missing:
        selected = ("First", "Recover")
        rejected, status = "First", 5
        token = bridge["First"]
        offset = call_offset(relay, token, "First")
        reason = "assembly: missing identity [Relay.dll!Relay.Node.First]"
    else:
        selected = METHODS
        rejected, status = "FrameOverflow", 7
        token = entry[rejected]
        offset = call_offset(app, token, ".ctor", 0x73)
        reason = "managed stack frame limit [Entry.dll!Entry.FrameOverflow]"
    cases = work / (prefix + ".tsv")
    with cases.open("w", encoding="ascii") as stream:
        for name in selected:
            print("Entry", name, *expected[name], sep="\t", file=stream)
    deps = [work / "Relay.dll", fw / "System.Runtime.dll", fw / "System.Private.CoreLib.dll"]
    if not missing:
        deps.insert(0 if audit else 1, work / "Origin.dll")
    load = [arg for path in deps for arg in ("--load", path)]
    paths = [work / (prefix + suffix) for suffix in ("-raw.tsv", "-managed.tsv")] if audit else []
    result = subprocess.run([host, *load, work / "Entry.dll", cases, *paths], cwd=work,
                            capture_output=True, timeout=180)
    (work / (prefix + ".log")).write_bytes(result.stdout + result.stderr)
    accepted = [f"PASS Entry::{name} 5" for name in selected if name != rejected]
    accepted.append(f"NovaCLR priority methods={len(selected)} rows={len(selected) * 5} exceptions=0")
    diagnostics = []
    for x, y in zip(INPUTS, expected[rejected], strict=True):
        diagnostics.append(f"Entry::{rejected} input={x} expected={y} actual=-2147483648 status={status}")
        diagnostics.append(f"  invoke: 0x{token} IL_{offset:04X}: {reason}")
    require(result.returncode == 1 and result.stdout.decode("ascii").splitlines() == accepted and
            result.stderr.decode("ascii").splitlines() == diagnostics, "unexpected result " + prefix)
    if audit:
        trace(work, paths[1], images, ids, missing)


def verify(work, hosts, checkout):
    sys.path.insert(0, str(checkout / "tools/compat/bcl_audit"))
    from joint_pe import Image

    fw = Path(shutil.which("dotnet")).resolve(strict=True).parent / "shared/Microsoft.NETCore.App/10.0.14"
    files = [work / (module + ".dll") for module in MODULES]
    paths = [*files, fw / "System.Runtime.dll", fw / "System.Private.CoreLib.dll",
             hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    (work / "inputs.sha256").write_text("".join(f"{digest(p)}  {p.name}\n" for p in paths), encoding="ascii")
    with ExitStack() as resources:
        images = [resources.enter_context(closing(Image(path, digest(path)))) for path in files]
        ids = [tokens(image, owner) for image, owner in zip(images, ("Origin.Node", "Relay.Node", "Entry"))]
        expected = evidence(work, images, ids)
        for audit in (False, True):
            for missing in (False, True):
                exercise(work, hosts, fw, images, ids, expected, audit, missing)
    print(f"PASS {work.name} per host: 125 SDK results, 20 IL locations, 5 budget refusals, "
          "5 missing-image refusals, 5 additional recovery calls")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--sources", type=Path, default=HERE)
    parser.add_argument("--checkout", type=Path, default=HERE.parents[3])
    args = parser.parse_args()
    with ExitStack() as stack:
        if args.out is None:
            workdir = stack.enter_context(tempfile.TemporaryDirectory())
            args.out = Path(workdir) / "run"
        for mode in ("Release", "Debug"):
            work = args.out.resolve() / mode
            work.mkdir(parents=True)
            build(work, args.sources.resolve(strict=True), mode == "Debug")
            verify(work, args.hosts.resolve(strict=True), args.checkout.resolve(strict=True))


if __name__ == "__main__":
    main()
