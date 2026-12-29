"""TASK-041. Original Rune IL on Windows x64, SDK 10.0.403, .NET 10.0.14.

Use --host bcl_audit_host.exe --runtime FX --out NEW [--source decoder_inputs/RuneDecode.cs.in].
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, digest
from migration import require
from scalar_cases import framework


# Entry name, MethodDef, IL offset, MemberRef, CoreLib MethodDef, member, returns, unwinds.
SITES = [
    ("Single", 1, 0x2C, 0x06, "4ABA", ".ctor", 3, 2),
    ("Single", 1, 0x34, 0x07, "4ACF", "get_Value", 3, 0),
    ("Pair", 2, 0x4E, 0x0B, "4ABB", ".ctor", 3, 2),
    ("Pair", 2, 0x56, 0x07, "4ACF", "get_Value", 3, 0),
    ("Signed", 3, 0x04, 0x0C, "4ABC", ".ctor", 5, 0),
    ("Signed", 3, 0x24, 0x0C, "4ABC", ".ctor", 2, 3),
    ("Signed", 3, 0x2F, 0x07, "4ACF", "get_Value", 3, 0),
    ("Signed", 3, 0x4B, 0x07, "4ACF", "get_Value", 2, 0),
    ("Unsigned", 4, 0x16, 0x0D, "4ABD", ".ctor", 1, 4),
    ("Unsigned", 4, 0x1E, 0x07, "4ACF", "get_Value", 1, 0),
    ("Unsigned", 4, 0x2C, 0x0D, "4ABD", ".ctor", 4, 0),
    ("Unsigned", 4, 0x34, 0x07, "4ACF", "get_Value", 4, 0),
    ("Explicit", 5, 0x0D, 0x0E, "4AC5", "op_Explicit", 5, 0),
    ("Explicit", 5, 0x22, 0x0F, "4AC7", "op_Explicit", 4, 1),
    ("Explicit", 5, 0x29, 0x10, "4AC6", "op_Explicit", 1, 3),
    ("Explicit", 5, 0x31, 0x07, "4ACF", "get_Value", 1, 0),
    ("Explicit", 5, 0x38, 0x07, "4ACF", "get_Value", 1, 0),
    ("Explicit", 5, 0x40, 0x07, "4ACF", "get_Value", 1, 0),
    ("Decode", 6, 0x34, 0x06, "4ABA", ".ctor", 5, 0),
    ("Decode", 6, 0x45, 0x12, "4AD2", "DecodeFromUtf16", 5, 0),
    ("Decode", 6, 0x54, 0x07, "4ACF", "get_Value", 5, 0),
    ("Slice", 7, 0x2C, 0x12, "4AD2", "DecodeFromUtf16", 5, 0),
    ("Slice", 7, 0x3B, 0x07, "4ACF", "get_Value", 5, 0),
    ("Array", 8, 0x4C, 0x12, "4AD2", "DecodeFromUtf16", 5, 0),
    ("Array", 8, 0x5D, 0x07, "4ACF", "get_Value", 5, 0),
    ("Array", 8, 0x84, 0x12, "4AD2", "DecodeFromUtf16", 5, 0),
    ("Array", 8, 0x96, 0x07, "4ACF", "get_Value", 5, 0),
    ("Tail", 9, 0x39, 0x16, "4AD4", "DecodeLastFromUtf16", 5, 0),
    ("Tail", 9, 0x48, 0x07, "4ACF", "get_Value", 5, 0),
    ("Properties", 10, 0x2B, 0x0C, "4ABC", ".ctor", 5, 0),
    ("Properties", 10, 0x32, 0x07, "4ACF", "get_Value", 5, 0),
    ("Properties", 10, 0x39, 0x17, "4AC9", "get_IsAscii", 5, 0),
    ("Properties", 10, 0x44, 0x18, "4ACA", "get_IsBmp", 5, 0),
    ("Properties", 10, 0x52, 0x19, "4ACB", "get_Plane", 5, 0),
    ("Properties", 10, 0x5C, 0x1A, "4ACD", "get_Utf16SequenceLength", 5, 0),
    ("Properties", 10, 0x6A, 0x1B, "4ACE", "get_Utf8SequenceLength", 5, 0),
]


def rows(path):
    return [line.split("\t") for line in path.read_text("ascii").splitlines()]


def check(dll, out):
    cases = rows(out / "cases.tsv")
    require([row[1] for row in cases] == list(dict.fromkeys(x[0] for x in SITES))
            and all(len(row) == 7 and row[0] == "Entry" for row in cases), "reference inventory")
    # Decode packs status, consumed UTF-16 units and scalar in separate bit ranges.
    samples = {r[1]: [int(v) for v in r[2:]] for r in cases}
    unpack = lambda x: (x >> 24, (x >> 21) & 7, x & 0x1fffff)
    require([unpack(x) for x in samples["Decode"]] == [
        (2, 0, 0xfffd), (2, 1, 0xfffd), (3, 1, 0xfffd), (3, 1, 0xfffd), (0, 2, 0x10ffff)
    ], "empty, incomplete, invalid and supplementary reference cases")
    require([unpack(x) for x in samples["Tail"]] == [
        (2, 0, 0xfffd), (2, 1, 0xfffd), (3, 1, 0xfffd), (0, 1, 65), (0, 2, 0x10ffff)
    ], "backward reference cases")

    app = digest(dll)
    expected = Counter()
    for caller, owner, offset, raw, method, name, returned, unwound in SITES:
        key = (f"Entry::{caller}", app, f"06{owner:06X}", f"IL_{offset:04X}", f"0A{raw:06X}",
               CORE, "0600" + method, "System.Text.Rune::" + name)
        expected[key + ("enter",)] += returned + unwound
        expected[key + ("return",)] += returned
        if unwound:
            expected[key + ("unwind",)] += unwound

    roots, nested, stack, dispatch = Counter(), Counter(), [], []
    for event in rows(out / "positive.managed"):
        caller, source, owner, offset, raw, dest, method, name, action = event
        require(dest == CORE and source in (CORE, app), "unregistered assembly")
        if source == app and name.startswith("System.Text.Rune::"):
            roots[tuple(event)] += 1
            if action in ("return", "unwind"):
                route = "20000" if action == "return" else "20001"
                dispatch.append((caller, owner, offset, raw, name, route, method))
        if action in ("return", "unwind"):
            require(stack and stack.pop() == event[:-1], "unbalanced managed call")
            continue
        if stack:
            require(source == CORE and caller == stack[-1][0] and owner == stack[-1][6],
                    "wrong nested caller")
            nested[owner, offset, raw, method, action] += 1
        else:
            require(source == app, "missing caller")
        if action == "enter":
            stack.append(event[:-1])
        else:
            require(action in ("service", "throw") and not name.startswith("System.Text.Rune::"),
                    "unexpected service or throw site")
    require(not stack and roots == expected, "incomplete Rune IL calls")
    for owner, offset, raw, method, count in [
        ("4ABC", "0002", "06004ABD", "4ABD", 20),  # signed .ctor -> unsigned .ctor
        ("4ABB", "0003", "06000E77", "0E77", 5),   # Char.ConvertToUtf32
        ("4ABB", "0009", "06004ABE", "4ABE", 3),   # private .ctor after conversion
        ("4AD2", "0002", "0A000128", "1CDB", 20),  # ReadOnlySpan<char>.IsEmpty
        ("4AD2", "0015", "06004AE6", "4AE6", 18),
        ("4AD2", "0038", "06004AE7", "4AE7", 13),
        ("4AD4", "0020", "06004AE6", "4AE6", 4),
        ("4AD4", "004D", "06004AE7", "4AE7", 1),
    ]:
        require(nested["0600" + owner, "IL_" + offset, raw, "0600" + method, "enter"] == count,
                owner + " IL_" + offset)
    for method, action, count in [("1CD9", "enter", 36), ("1CDA", "enter", 34),
                                  ("4ACC", "enter", 13), ("8364", "service", 36)]:
        require(sum(n for (_, _, _, target, what), n in nested.items()
                    if target == "0600" + method and what == action) == count, method + " " + action)

    actual = []
    audit = rows(out / "positive.audit")
    require(not any(row[2] == "10082" for row in audit), "native Rune dispatch")
    for i, (name, offset, route, method, caller, owner) in enumerate(audit):
        if not name.startswith("System.Text.Rune::"):
            continue
        require(i and audit[i - 1][2] in ("28", "73"), "missing call or newobj")
        raw = audit[i - 1][3]
        require(audit[i - 1] == [caller, offset, audit[i - 1][2], raw, caller, owner], "call site")
        actual.append((caller, owner, offset, raw, name, route, method))
    require(actual == dispatch, "audit and managed dispatch differ")


def invoke(host, images, dll, cases, out, label):
    loads = [arg for image in images for arg in ("--load", image)]
    audit = out / (label + ".audit")
    managed = out / (label + ".managed")
    result = subprocess.run([host, *loads, dll, cases, audit, managed], cwd=out,
                            capture_output=True, timeout=240)
    (out / (label + ".log")).write_bytes(result.stdout + result.stderr)
    return result


def reject(host, images, dll, out):
    image = dll.read_bytes()
    cases = (out / "cases.tsv").read_bytes().splitlines(keepends=True)

    def invalid(label, old=None, new=None, method=b"Slice", dependencies=images, status=5):
        fixture = dll
        if old is not None:
            require(image.count(old) == 1 and len(new) == len(old), label + " fixture")
            fixture = out / (label + ".dll")
            fixture.write_bytes(image.replace(old, new))
        chosen = out / (label + ".tsv")
        chosen.write_bytes(next(line for line in cases if line.split(b"\t")[1] == method))
        result = invoke(host, dependencies, fixture, chosen, out, label)
        sentinel = f"actual=-2147483648 status={status}".encode("ascii")
        log = result.stdout + result.stderr
        require(result.returncode == 1 and log.count(sentinel) == 5 and b"sentinel overwritten" not in log,
                label + " must fail at bind or verification")
        require(not rows(out / (label + ".audit")) and not rows(out / (label + ".managed")),
                label + " executed")

    # Coded TypeRefs 0x41 OperationStatus, 0x3d ReadOnlySpan, 0x49 Span, 0x1d Rune, 0x65 Int32.
    sig = bytes.fromhex("0E 00 03 11 41 15 11 3D 01 03 10 11 1D 10 08")
    for label, pos, value in [("enum", 4, 0x65), ("span", 7, 0x49), ("item", 9, 7),
                              ("rune", 12, 0x65), ("count", 14, 9)]:
        invalid(label, sig, sig[:pos] + bytes([value]) + sig[pos + 1:])
    invalid("ctor", bytes.fromhex("04 20 01 01 03"), bytes.fromhex("04 20 01 01 07"), method=b"Single")
    # Replace the count local's address with the Rune local's address. Both cells are four bytes.
    invalid("alias", bytes.fromhex("12 01 12 02 28 12 00 00 0A"),
            bytes.fromhex("12 01 12 01 28 12 00 00 0A"), status=3)
    invalid("no_core", dependencies=images[:1])
    invalid("no_facade", dependencies=images[1:])
    invalid("no_loads", dependencies=(), method=b"Single")


def run(host, runtime, out, source):
    images = framework(runtime)
    out.mkdir(parents=True)
    # Pin Roslyn and reference assemblies. The MemberRef and IL offset checks are compiler-specific.
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneDecode.dll"
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-deterministic+",
                    "-optimize+", "-langversion:14", "-target:exe", "-out:" + str(dll),
                    *["-r:" + str(refs / (n + ".dll")) for n in ("System.Runtime", "System.Console", "System.Memory")],
                    source], cwd=out, check=True, timeout=120)
    dll.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii")
    ref = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", dll],
                         cwd=out, check=True, capture_output=True, timeout=90)
    require(not ref.stderr, "reference runtime diagnostic")
    table = out / "cases.tsv"
    table.write_bytes(ref.stdout)
    result = invoke(host, images, dll, table, out, "positive")
    require(result.returncode == 0 and not result.stderr and b"methods=10 rows=50 exceptions=0" in result.stdout,
            "unexpected Rune result, see positive.log")
    check(dll, out)
    reject(host, images, dll, out)
    print("PASS Rune constructors, values and UTF-16 status, scalar and consumed outputs, 10 rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("decoder_inputs") / "RuneDecode.cs.in", type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
