"""Live CoreLib scalar leaves, six candidate sites and three already-linked controls.

Run with --plain EXE --audit EXE --out NEW [--replay REF]. The default
requires six new CoreLib entries. Pass --expect ny7 to check the old hosts,
or --expect ascii or --expect pointers to check only one promoted group.
Use --operators for the independent 16-method Single/Double MemberRef input.
"""
from pathlib import Path
import argparse
import csv
import hashlib
import json
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


# Source method order in ScalarLeaf.cs, call offset, target MethodDef and old service.
METHODS = [
    ("AsciiByte", 0x14, "System.Text.Ascii::IsValid", "0600486E", "100E4", "00000000"),
    ("AsciiChar", 0x14, "System.Text.Ascii::IsValid", "0600486F", "100E4", "00000001"),
    ("SignedAdd", 0x0b, "System.IntPtr::Add", "06001841", "10057", "00000020"),
    ("SignedSubtract", 0x0b, "System.IntPtr::Subtract", "06001843", "10057", "00000022"),
    ("UnsignedAdd", 0x0b, "System.UIntPtr::Add", "060029CD", "10057", "00000021"),
    ("UnsignedSubtract", 0x0b, "System.UIntPtr::Subtract", "060029CF", "10057", "00000023"),
    ("Even", 0x01, "System.Int32::IsEvenInteger", "060016B5", None, None),
    ("NaN", 0x0d, "System.Single::IsNaN", "06001D95", None, None),
    ("Letter", 0x05, "System.Char::IsAsciiLetter", "06000E2C", None, None),
]
MODES = {"ny7": set(), "ascii": {"100E4"}, "pointers": {"10057"}, "all": {"100E4", "10057", "100E5"}}
RUNTIME = {
    "System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"],
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
}


def operator_methods():
    names = ("Equality", "Inequality", "LessThan", "GreaterThan", "LessThanOrEqual", "GreaterThanOrEqual")
    for kind, tag, comparisons, degrees in (("Single", 12, 0x06001D9F, 0x06001E48),
                                            ("Double", 13, 0x06001218, 0x060012C0)):
        for i, suffix in enumerate(names):
            yield (kind + suffix, 6, "System." + kind + "::op_" + suffix, f"{comparisons + i:08X}",
                   "100E5", f"{0x6B + i:06X}{tag:02X}")
        for i, suffix in enumerate(("DegreesToRadians", "RadiansToDegrees")):
            yield (kind + suffix, 8, "System." + kind + "::" + suffix, f"{degrees + i:08X}", None, None)


def build(dotnet, out, program, source=None):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / (program + ".runtimeconfig.json")).write_text(json.dumps(cfg), encoding="ascii")
    if source is None:
        shutil.copyfile(Path(__file__).with_name(program + ".cs"), out / (program + ".cs"))
    else:
        (out / (program + ".cs")).write_text(source, encoding="ascii")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:" + program + ".dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], program + ".cs"],
                   cwd=out, check=True, timeout=100)
    if program == "EmitScalarOperators":
        subprocess.run([dotnet, program + ".dll"], cwd=out, check=True, timeout=60)
        return
    with (out / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, program + ".dll"], cwd=out, stdout=stream, check=True, timeout=60)


def rows(path):
    with path.open(encoding="utf8", newline="") as stream:
        return list(csv.reader(stream, delimiter="\t"))


def verify(out, dll, expect):
    app = hashlib.sha256(dll.read_bytes()).hexdigest()
    core = RUNTIME["System.Private.CoreLib.dll"]
    dispatch = iter(rows(out / "dispatch.tsv"))
    managed = iter(rows(out / "managed.tsv"))
    entered = 0
    operators = dll.stem == "ScalarOperators"
    methods = list(operator_methods()) if operators else METHODS
    for i, (name, offset, owner, token, service, key) in enumerate(methods, 1):
        entry, source = dll.stem + "::" + name, f"06{i:06X}"
        il, member = f"IL_{offset:04X}", f"0A{i if operators else i + 5:06X}"
        original = service is None or service in MODES[expect]
        for _ in range(5):
            if next(dispatch, []) != [entry, il, "28", member, entry, source]:
                raise ValueError(f"missing or reordered physical call for {entry}")
            event = next(dispatch, [])
            if not original:
                if event != [entry, il, service, key, entry, source]:
                    raise ValueError(f"changed native control {entry} {event}")
                continue
            if event not in ([owner, il, op, token, entry, source] for op in ("20000", "20001")):
                raise ValueError(f"missing original IL dispatch for {entry} {event}")
            for kind in ("enter", "return"):
                actual = next(managed, [])
                if actual != [entry, app, source, il, member, core, token, owner, kind]:
                    raise ValueError(f"incorrect {kind} for {entry} {actual}")
            entered += 1
    if next(dispatch, None) is not None or next(managed, None) is not None:
        raise ValueError("unexpected extra events")
    count = len(methods) * 5
    print(f"PASS {dll.stem} {expect}, two hosts, {count} rows, {entered} original calls, {count - entered} native calls")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--expect", choices=MODES, default="all")
    parser.add_argument("--operators", action="store_true")
    args = parser.parse_args()
    if args.operators and args.expect not in ("ny7", "all"):
        parser.error("--operators requires --expect ny7 or --expect all")
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    out = args.out.resolve()
    out.mkdir(parents=True)
    data = args.replay.resolve() if args.replay else out
    program = "EmitScalarOperators" if args.operators else "ScalarLeaf"
    if not args.replay:
        build(dotnet, data, program)
    if (data / (program + ".cs")).read_bytes() != Path(__file__).with_name(program + ".cs").read_bytes():
        raise ValueError("stale source")
    dll = data / ("ScalarOperators.dll" if args.operators else "ScalarLeaf.dll")
    oracle = data / "oracle.tsv"
    methods = list(operator_methods()) if args.operators else METHODS
    tests = rows(oracle)
    if [r[:2] for r in tests] != [[dll.stem, m[0]] for m in methods] or any(len(r) != 7 for r in tests):
        raise ValueError("incomplete oracle")
    for label, host in (("plain", args.plain), ("audit", args.audit)):
        traces = [out / "dispatch.tsv", out / "managed.tsv"] if label == "audit" else []
        proc = subprocess.run([host.resolve(), "--load", runtime / "System.Runtime.dll",
                               "--load", runtime / "System.Private.CoreLib.dll", dll, oracle, *traces],
                              capture_output=True, timeout=90)
        (out / (label + ".log")).write_bytes(proc.stdout + proc.stderr)
        summary = f"methods={len(methods)} rows={len(methods) * 5} exceptions=0"
        if proc.returncode or summary.encode() not in proc.stdout:
            raise ValueError(f"{label} differential failed")
    verify(out, dll, args.expect)


if __name__ == "__main__":
    main()
