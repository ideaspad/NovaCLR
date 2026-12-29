"""TASK-041. Original UTF-16/UTF-8 Rune encoders on Windows x64 and .NET 10.0.14.

Use --host bcl_audit_host.exe --runtime FX --out NEW [--source RuneEncode.cs.in].
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, digest
from migration import require
from rune_utf16_decode import invoke, rows
from scalar_cases import framework


# SDK 10.0.403. Application MethodDef, IL, MemberRef, CoreLib MethodDef, returns and unwinds.
SITES = [
    ("Lengths", 2, 0x35, 0x07, "4ACD", 5, 0),
    ("Lengths", 2, 0x3F, 0x08, "4ACE", 5, 0),
    ("Exact16", 3, 0x39, 0x07, "4ACD", 5, 0),
    ("Exact16", 3, 0x4F, 0x0B, "4AEA", 5, 0),
    ("Short16", 4, 0x39, 0x07, "4ACD", 5, 0),
    ("Short16", 4, 0x52, 0x0B, "4AEA", 5, 0),
    ("Short16", 4, 0x8E, 0x0B, "4AEA", 5, 0),
    ("Short16", 4, 0xC8, 0x0B, "4AEA", 5, 0),
    ("Throw16", 5, 0x39, 0x07, "4ACD", 5, 0),
    ("Throw16", 5, 0x4C, 0x0D, "4AD6", 0, 5),
    ("Throw16", 5, 0xA6, 0x0D, "4AD6", 5, 0),
    ("Exact8", 6, 0x39, 0x08, "4ACE", 5, 0),
    ("Exact8", 6, 0x4F, 0x13, "4AEC", 5, 0),
    ("Short8", 7, 0x39, 0x08, "4ACE", 5, 0),
    ("Short8", 7, 0x52, 0x13, "4AEC", 5, 0),
    ("Short8", 7, 0x8E, 0x13, "4AEC", 5, 0),
    ("Short8", 7, 0xC8, 0x13, "4AEC", 5, 0),
    ("Throw8", 8, 0x39, 0x08, "4ACE", 5, 0),
    ("Throw8", 8, 0x4C, 0x15, "4AD7", 0, 5),
    ("Throw8", 8, 0xA6, 0x15, "4AD7", 5, 0),
    ("Boundaries", 9, 0x60, 0x13, "4AEC", 5, 0),
    ("Boundaries", 9, 0x79, 0x0B, "4AEA", 5, 0),
    ("Empty", 10, 0x25, 0x13, "4AEC", 5, 0),
    ("Empty", 10, 0x39, 0x0B, "4AEA", 5, 0),
    ("StackBytes", 11, 0x40, 0x08, "4ACE", 5, 0),
    ("StackBytes", 11, 0x59, 0x13, "4AEC", 14, 0),
    ("StackBytes", 11, 0xA6, 0x15, "4AD7", 5, 0),
]
NAMES = {
    "4ACD": "get_Utf16SequenceLength", "4ACE": "get_Utf8SequenceLength",
    "4AD6": "EncodeToUtf16", "4AD7": "EncodeToUtf8",
    "4AEA": "TryEncodeToUtf16", "4AEC": "TryEncodeToUtf8",
}


def check(dll, out):
    table = rows(out / "cases.tsv")
    require([r[1] for r in table] == list(dict.fromkeys(s[0] for s in SITES)) and
            all(len(r) == 7 and r[0] == "Entry" for r in table), "unexpected reference cases")
    require(table[0][2:] == ["101", "102", "103", "103", "204"], "scalar length boundaries")
    for _, method, *values in table:
        if method in ("Short8", "Short16", "Exact8", "Exact16", "StackBytes", "Boundaries", "Empty"):
            require(all(int(x) not in range(-5, 0) for x in values), method + " oracle rejected a write")
    app = digest(dll)
    expected = Counter()
    for caller, owner, offset, raw, target, returned, unwound in SITES:
        key = (f"Entry::{caller}", app, f"06{owner:06X}", f"IL_{offset:04X}", f"0A{raw:06X}",
               CORE, "0600" + target, "System.Text.Rune::" + NAMES[target])
        expected[key + ("enter",)] += returned + unwound
        if returned:
            expected[key + ("return",)] += returned
        if unwound:
            expected[key + ("unwind",)] += unwound

    roots, calls, stack, dispatch = Counter(), Counter(), [], []
    for row in rows(out / "positive.managed"):
        caller, source, owner, offset, raw, dest, target, name, action = row
        require(dest == CORE and source in (CORE, app), "unexpected caller or callee module")
        if source == app and target[4:] in NAMES:
            roots[tuple(row)] += 1
            if action in ("return", "unwind"):
                route = "20000" if action == "return" else "20001"
                dispatch.append((caller, owner, offset, raw, name, route, target))
        if action in ("return", "unwind"):
            require(stack and stack.pop() == row[:-1], "unbalanced call or exception")
            continue
        if stack:
            require(source == CORE and caller == stack[-1][0] and owner == stack[-1][6], "nested caller")
            calls[owner, raw, target, action] += 1
        else:
            require(source == app, "unexpected root")
        if action == "enter":
            stack.append(row[:-1])
        else:
            require(action in ("throw", "service") and not name.startswith("System.Text.Rune::"),
                    "unexpected Rune boundary")
    require(not stack and roots == expected, "original Rune sites")
    for owner, raw, target, n in [
        ("4ACD", "06004B6C", "4B6C", 20), ("4ACE", "06004B6E", "4B6E", 25),
        ("4AD6", "06004AEA", "4AEA", 10), ("4AD7", "06004AEC", "4AEC", 15),
        ("4AEA", "06004AEB", "4AEB", 40), ("4AEC", "06004AED", "4AED", 59),
        ("4AEB", "0A0002EE", "1E7B", 40), ("4AED", "0A000812", "1E7B", 59),
        ("4AEB", "0A00013A", "1E79", 26), ("4AED", "0A0000BA", "1E79", 68),
        ("4AEB", "0A00002B", "1E7A", 10), ("4AED", "0A0000B9", "1E7A", 77),
        ("4AEB", "06004B6D", "4B6D", 6), ("4AEB", "06004ACA", "4ACA", 24),
        ("4AED", "06004AC9", "4AC9", 42), ("4AED", "06004ACF", "4ACF", 52),
        ("4AD6", "0600244B", "244B", 5), ("4AD7", "0600244B", "244B", 5),
        ("244B", "0600207D", "207D", 10),
    ]:
        require(calls["0600" + owner, raw, "0600" + target, "enter"] == n, owner + " -> " + target)
    require(calls["0600244B", "00000000", "0600244B", "throw"] == 10, "short destination throw")
    audit = rows(out / "positive.audit")
    require(not any(r[2] == "10082" for r in audit), "native Rune dispatch")
    actual = []
    for i, (name, offset, route, target, caller, owner) in enumerate(audit):
        if target[4:] in NAMES and route in ("20000", "20001"):
            require(i > 0, "missing call site")
            raw = audit[i - 1][3]
            require(audit[i - 1] == [caller, offset, "28", raw, caller, owner], "invalid call site")
            actual.append((caller, owner, offset, raw, name, route, target))
    require(actual == dispatch, "inconsistent managed dispatch order")


def reject(host, images, dll, out):
    image = dll.read_bytes()
    rows_in = (out / "cases.tsv").read_bytes().splitlines(keepends=True)

    def change(label, case, content, offset, replacement, status=5):
        old = bytes.fromhex(content)
        require(image.count(old) == 1 and old[offset] != replacement, label + " fixture")
        new = old[:offset] + bytes([replacement]) + old[offset + 1:]
        fixture = out / (label + ".dll")
        fixture.write_bytes(image.replace(old, new))
        selected = out / (label + ".tsv")
        selected.write_bytes(next(row for row in rows_in if row.split(b"\t")[1] == case.encode("ascii")))
        result = invoke(host, images, fixture, selected, out, label)
        log = result.stdout + result.stderr
        sentinel = f"actual=-2147483648 status={status}".encode("ascii")
        require(result.returncode == 1 and log.count(sentinel) == 5 and b"sentinel overwritten" not in log,
                label + " must fail before execution")
        require(not rows(out / (label + ".audit")) and not rows(out / (label + ".managed")),
                label + " reached execution")

    # TypeRef 0x21 is Span<T>, 0x1d is Rune in this caller. Equal element
    # widths or output storage widths do not confer the same signature.
    sig16 = "0A 20 02 02 15 11 21 01 03 10 08"
    sig8 = "0A 20 02 02 15 11 21 01 05 10 08"
    change("span", "Exact16", sig16, 6, 0x1d)
    change("unit", "Exact16", sig16, 8, 7)
    change("byte", "Exact8", sig8, 8, 4)
    change("result", "Exact8", sig8, 3, 8)
    change("count", "Exact16", sig16, 10, 9)
    change("wrong_width", "Throw8", "08 20 01 08 15 11 21 01 05", 8, 3)
    # Pass the Rune receiver or the Span local instead of the Int32 out local.
    change("alias", "Exact16", "18 09 28 0A 00 00 0A 12 04 28 0B 00 00 0A", 8, 0, 3)
    change("address", "Exact8", "18 09 28 12 00 00 0A 12 04 28 13 00 00 0A", 8, 2, 3)


def run(host, runtime, out, source):
    images = framework(runtime)
    out.mkdir(parents=True)
    # Pin Roslyn and reference assemblies. The MemberRef and IL offset checks are compiler-specific.
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneEncode.dll"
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
    print("PASS Rune encoder IL, array and stack writes, exceptions and 8 binding or verification rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("RuneEncode.cs.in"), type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
