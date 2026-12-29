"""TASK-041. Original Rune classes and UTF-8 writes on Windows x64 and .NET 10.0.14.

Use --host bcl_audit_host.exe --runtime FX --out NEW [--source RuneClasses.cs.in].
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, digest
from migration import require
from rune_utf16_decode import invoke, rows
from scalar_cases import framework


# Application row, IL offset and MemberRef are pinned by SDK 10.0.403.
# For each call assert the exact CoreLib definition, return and unwind counts.
NAMES = {
    "4AF1": "GetUnicodeCategory", "4AF0": "GetNumericValue", "4AFA": "IsDigit",
    "4AFB": "IsLetter", "4AFC": "IsLetterOrDigit", "4AFD": "IsLower", "4AFE": "IsNumber",
    "4AFF": "IsPunctuation", "4B00": "IsSeparator", "4B01": "IsSymbol", "4B02": "IsUpper",
    "4B03": "IsWhiteSpace", "4AD7": "EncodeToUtf8", "4AEC": "TryEncodeToUtf8",
    "4AD3": "DecodeFromUtf8", "4AD5": "DecodeLastFromUtf8",
}
SITES = [
    ("Classes", 1, 0x13F, 7, "4AF1", 30, 0),
    ("Classes", 1, 0x1E4, 18, "4AF0", 30, 0),
    ("OnlyCategory", 2, 9, 7, "4AF1", 5, 0),
    ("OnlyNumber", 3, 9, 18, "4AF0", 5, 0),
    ("OnlyLetter", 4, 9, 9, "4AFB", 5, 0),
    ("ArraySnapshot", 6, 0x8C, 22, "4AEC", 5, 0),
    ("ArraySnapshot", 6, 0xCD, 22, "4AEC", 5, 0),
    ("ArraySnapshot", 6, 0x13F, 23, "4AD7", 0, 5),
    ("ArraySnapshot", 6, 0x1A2, 28, "4AD3", 5, 0),
    ("ArraySnapshot", 6, 0x1C4, 7, "4AF1", 5, 0),
    ("StackSnapshot", 7, 0x7B, 21, "1E8C", 0, 5),
    ("StackSnapshot", 7, 0xE5, 22, "4AEC", 5, 0),
    ("StackSnapshot", 7, 0x127, 23, "4AD7", 5, 0),
    ("StackSnapshot", 7, 0x172, 34, "4AD5", 5, 0),
    ("StackSnapshot", 7, 0x191, 15, "4B01", 5, 0),
]
for i, offset in enumerate((0x148, 0x152, 0x15F, 0x16C, 0x179, 0x187, 0x195, 0x1A3, 0x1B4, 0x1C5)):
    SITES.append(("Classes", 1, offset, i + 8, f"{0x4AFA+i:04X}", 30, 0))
PHASES = ("Before", "Rejected", "Written", "AfterThrow")
for phase in PHASES[1:]:
    SITES.append((phase, 8, 0x5E, 22, "4AEC", 5, 0))
for phase in PHASES[2:]:
    SITES.append((phase, 8, 0x7B, 22, "4AEC", 5, 0))
SITES.append(("AfterThrow", 8, 0x9A, 23, "4AD7", 0, 5))


def relevant(target, owner, offset):
    return target[4:] in NAMES or (target, owner, offset) == ("06001E8C", "06000007", "IL_007B")


def check(dll, out):
    table = rows(out / "cases.tsv")
    names = ["Classes", "OnlyCategory", "OnlyNumber", "OnlyLetter", "ArraySnapshot", "StackSnapshot", *PHASES]
    require([r[1] for r in table] == names and all(len(r) == 7 and r[0] == "Entry" for r in table),
            "reference inventory")
    for _, method, *values in table:
        if method.endswith("Snapshot"):
            require(all(int(x) not in range(-8, 0) for x in values), method + " guard failed")
    snapshots = {name: [(int(x) & 0xffffffff).to_bytes(4, "little").hex() for x in words]
                 for _, name, *words in table if name in PHASES}
    require(snapshots["Before"] == snapshots["Rejected"] == ["22334455"] * 5, "short write")
    require(snapshots["Written"] == snapshots["AfterThrow"] ==
            ["41334455", "dfbf4455", "e282ac55", "f0908080", "f48fbfbf"], "post-exception bytes")
    (out / "snapshots.tsv").write_text(
        "".join("\t".join([phase, *snapshots[phase]]) + "\n" for phase in PHASES), encoding="ascii")
    app = digest(dll)
    expected = Counter()
    for caller, owner, offset, raw, target, returned, unwound in SITES:
        name = "System.Span`1::Slice" if target == "1E8C" else "System.Text.Rune::" + NAMES[target]
        key = (f"Entry::{caller}", app, f"06{owner:06X}", f"IL_{offset:04X}", f"0A{raw:06X}",
               CORE, "0600" + target, name)
        expected[key + ("enter",)] += returned + unwound
        if returned:
            expected[key + ("return",)] += returned
        if unwound:
            expected[key + ("unwind",)] += unwound

    roots, calls, stack, dispatch = Counter(), Counter(), [], []
    services = Counter()
    for row in rows(out / "positive.managed"):
        caller, source, owner, offset, raw, dest, target, name, action = row
        require(dest == CORE and source in (CORE, app), "unexpected caller or callee module")
        if source == app and relevant(target, owner, offset):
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
        elif action == "service":
            services[target, name] += 1
        else:
            require(action == "throw" and target in ("0600244A", "0600244B"), "unexpected exception")
    require(not stack and roots == expected, "original Rune sites")
    unsafe = "System.Runtime.CompilerServices.Unsafe::"
    require(services == {
        ("06008364", unsafe + "Add"): 648,
        ("06008367", unsafe + "AddByteOffset"): 972,
        ("06008379", unsafe + "ReadUnaligned"): 263,
        ("06001F56", "System.SR::GetResourceString"): 10,
        ("06000C8A", "System.ArgumentException::.ctor"): 10,
        ("06000C9E", "System.ArgumentOutOfRangeException::.ctor"): 5,
    }, "unexpected native service")
    # Real ASCII RVA, non-ASCII category and numeric readers, and the original
    # methods that must still own UTF-8 writes and short-buffer exceptions.
    for owner, raw, target, n in [
        ("4AF1", "06004AB9", "4AB9", 47), ("4AF1", "0A000275", "1CD9", 47),
        ("4AFC", "06004AB9", "4AB9", 10), ("4AFC", "0A000275", "1CD9", 10),
        ("4B03", "06004AB9", "4AB9", 10), ("4B03", "0A000275", "1CD9", 10),
        ("4AF1", "06004AF2", "4AF2", 88), ("4AF2", "0600338A", "338A", 208),
        ("338A", "0600338E", "338E", 208), ("338E", "06003395", "3395", 208),
        ("3390", "06003392", "3392", 223), ("3390", "06003393", "3393", 223),
        ("3390", "06003394", "3394", 223), ("4B03", "0600337F", "337F", 15),
        ("4AF0", "06003381", "3381", 20), ("3381", "06003384", "3384", 20),
        ("3384", "06003391", "3391", 20), ("3384", "0600339C", "339C", 20),
        ("4AD7", "06004AEC", "4AEC", 15), ("4AEC", "06004AED", "4AED", 55),
        ("4AD7", "0600244B", "244B", 10),
    ]:
        require(calls["0600" + owner, raw, "0600" + target, "enter"] == n, owner + " -> " + target)
    require(calls["0600244B", "00000000", "0600244B", "throw"] == 10, "short destination throw")
    require(calls["0600244A", "00000000", "0600244A", "throw"] == 5, "invalid slice throw")
    audit = rows(out / "positive.audit")
    require(not any(r[2] == "10082" for r in audit), "native Rune dispatch")
    actual = []
    for i, (name, offset, route, target, caller, owner) in enumerate(audit):
        if relevant(target, owner, offset) and route in ("20000", "20001"):
            require(i > 0, "missing call site")
            raw = audit[i - 1][3]
            method = "Entry::Capture" if owner == "06000008" else caller
            require(audit[i - 1] == [method, offset, "28", raw, caller, owner], "invalid call site")
            actual.append((caller, owner, offset, raw, name, route, target))
    require(actual == dispatch, "inconsistent managed dispatch order")


def reject(host, images, dll, out):
    image = dll.read_bytes()
    rows_in = (out / "cases.tsv").read_bytes().splitlines(keepends=True)

    def change(label, case, content=None, offset=0, replacement=0, status=5, loads=images):
        fixture = dll
        if content is not None:
            old = bytes.fromhex(content)
            require(image.count(old) == 1 and old[offset] != replacement, label + " fixture")
            new = old[:offset] + bytes([replacement]) + old[offset + 1:]
            fixture = out / (label + ".dll")
            fixture.write_bytes(image.replace(old, new))
        selected = out / (label + ".tsv")
        selected.write_bytes(next(row for row in rows_in if row.split(b"\t")[1] == case.encode("ascii")))
        result = invoke(host, loads, fixture, selected, out, label)
        log = result.stdout + result.stderr
        require(result.returncode == 1 and b"sentinel overwritten" not in log, label + " must fail")
        inputs = (0, 1, -1, -2147483648, 2147483647)
        # consumer.c chooses INT_MAX when the expected value equals INT_MIN.
        expected = rows(selected)[0][2:]
        require(len(expected) == len(inputs), label + " row width")
        for value, answer in zip(inputs, expected):
            sentinel = 2147483647 if int(answer) == -2147483648 else -2147483648
            prefix = f"Entry::{case} input={value} expected={answer} actual={sentinel} status={status}"
            require(log.count(prefix.encode("ascii")) == 1, label + " output or status")
        require(not rows(out / (label + ".audit")) and not rows(out / (label + ".managed")),
                label + " reached execution")

    # 0x39 is UnicodeCategory and 0x1d Rune. They are distinct named value types.
    change("return_type", "OnlyCategory", "06 00 01 11 39 11 1D", 4, 0x1d)
    change("argument", "OnlyCategory", "06 00 01 11 39 11 1D", 6, 0x39)
    change("single", "OnlyNumber", "05 00 01 0D 11 1D", 3, 0x0c)
    change("int_result", "OnlyLetter", "05 00 01 02 11 1D", 3, 8)
    change("byte_view", "StackSnapshot", "0A 20 02 02 15 11 21 01 05 10 08", 8, 4)
    change("unsigned_count", "ArraySnapshot", "0A 20 02 02 15 11 21 01 05 10 08", 10, 9)
    # Supply the Rune local's address in place of the verified count slot.
    change("bad_output", "Written", "01 17 08 28 15 00 00 0A 12 03 28 16 00 00 0A", 9, 0, 3)
    change("no_core", "OnlyCategory", loads=images[:1])
    change("no_facade", "OnlyLetter", loads=images[1:])
    change("no_loads", "OnlyNumber", loads=())


def run(host, runtime, out, source):
    images = framework(runtime)
    out.mkdir(parents=True)
    # Pin Roslyn and reference assemblies. The MemberRef and IL offset checks are compiler-specific.
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneClasses.dll"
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
    print("PASS Rune category, numeric value and predicates, UTF-8 snapshots and 10 rejection groups")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("RuneClasses.cs.in"), type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
