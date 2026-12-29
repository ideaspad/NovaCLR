"""TASK-041. Original Char and Rune invariant casing on Windows x64, .NET 10.0.14.

Use --host bcl_audit_host.exe --runtime FX --out NEW [--source RuneCasing.cs.in].
"""
import argparse
from collections import Counter
import os
from pathlib import Path
import subprocess

from decimal_cases import CORE, digest
from migration import require
from rune_utf16_decode import invoke, rows
from scalar_cases import framework


# SDK 10.0.403 caller MethodDef and IL, MemberRef, and CoreLib MethodDef.
SITES = [
    ("RuneUpper", 6, 11, 7, "4B07"), ("RuneLower", 7, 11, 9, "4B05"),
    ("UpperBoundary", 8, 11, 7, "4B07"), ("LowerBoundary", 9, 11, 9, "4B05"),
    ("CharUpper", 10, 7, 10, "0E43"), ("CharLower", 11, 7, 11, "0E46"),
    ("UpperSpecial", 12, 7, 10, "0E43"), ("LowerSpecial", 13, 7, 11, "0E46"),
    ("Shared", 14, 15, 7, "4B07"), ("Shared", 14, 21, 9, "4B05"),
    ("Shared", 14, 28, 10, "0E43"), ("Shared", 14, 43, 11, "0E46"),
    ("Invariant", 18, 8, 10, "0E43"), ("Invariant", 18, 22, 9, "4B05"),
]
NAMES = {
    "06004B07": "System.Text.Rune::ToUpperInvariant", "06004B05": "System.Text.Rune::ToLowerInvariant",
    "06000E43": "System.Char::ToUpperInvariant", "06000E46": "System.Char::ToLowerInvariant",
}


def check(dll, out):
    app = digest(dll)
    expected = Counter()
    for caller, owner, offset, raw, target in SITES:
        key = (f"Entry::{caller}", app, f"06{owner:06X}", f"IL_{offset:04X}", f"0A{raw:06X}",
               CORE, "0600" + target, NAMES["0600" + target])
        expected[key] = 5
    roots, calls, services = Counter(), Counter(), Counter()
    stack, dispatch = [], []
    for row in rows(out / "positive.managed"):
        caller, source, owner, offset, raw, dest, target, name, action = row
        require(dest == CORE and source in (CORE, app), "unexpected caller or callee module")
        if action == "return":
            require(stack and stack.pop() == row[:-1], "unbalanced managed return")
            if source == app and target in NAMES:
                roots[tuple(row[:-1])] += 1
                dispatch.append((caller, owner, offset, raw, name, target))
            continue
        if stack:
            require(source == CORE and caller == stack[-1][0] and owner == stack[-1][6], "nested caller")
            calls[owner, raw, target, action] += 1
        else:
            require(source == app and action == "enter", "unexpected root")
        if action == "enter":
            stack.append(row[:-1])
        else:
            require(action == "service", "unexpected managed event")
            services[target, name] += 1
    require(not stack and roots == expected, "missing or extra casing calls")
    unsafe = "System.Runtime.CompilerServices.Unsafe::"
    require(services == {
        ("06008362", unsafe + "As"): 54, ("06008364", unsafe + "Add"): 57,
        ("06008367", unsafe + "AddByteOffset"): 190, ("06008379", unsafe + "ReadUnaligned"): 61,
    }, "unexpected runtime service")

    # ASCII casing and the invariant branch run original IL. The same three
    # index levels serve casing and the seven non-ASCII category queries.
    def check_edge(parent, child, count, spec=None):
        key = "0600" + parent, spec or "0600" + child, "0600" + child, "service" if spec else "enter"
        require(calls[key] == count, parent + " -> " + child)

    for parent, child, count in [
        ("4B07", "4C29", 3), ("4B05", "4C28", 6), ("4B07", "3386", 12), ("4B05", "3388", 14),
        ("0E43", "38B1", 20), ("0E46", "38A6", 15), ("38B1", "38B3", 5), ("38A6", "38AF", 2),
        ("38B1", "36E2", 15), ("38A6", "36E1", 13), ("36E2", "3385", 15), ("36E1", "3387", 13),
        ("4B07", "3607", 12), ("4B05", "3607", 14), ("38B1", "3607", 15), ("38A6", "3607", 13),
        ("3607", "3613", 54), ("3390", "3392", 61), ("3390", "3393", 61), ("3390", "3394", 61),
        ("338E", "3390", 7), ("338E", "3395", 7),
    ]:
        check_edge(parent, child, count)
    for parent, table, count, unit in [
        ("3385", "3396", 15, True), ("3387", "3397", 13, True),
        ("3386", "3396", 12, False), ("3388", "3397", 14, False),
    ]:
        check_edge(parent, "3390", count)
        check_edge(parent, table, count)
        # Unsafe.As<byte, short/ushort> and Unsafe.Add<short/ushort>.
        check_edge(parent, "8362", count, "2B000112" if unit else "2B0000E4")
        check_edge(parent, "8364", count, "2B000844" if unit else "2B000845")

    audit = rows(out / "positive.audit")
    actual = []
    for i, (name, offset, route, target, caller, owner) in enumerate(audit):
        if route in ("10082", "1005E"):
            require(caller in ("Entry::Providers", "Entry::NullCulture", "Entry::Current"),
                    "invariant call used a native mapping")
        if route == "20000" and target in NAMES:
            require(i > 0, "missing call site")
            raw = audit[i - 1][3]
            require(audit[i - 1] == [caller, offset, "28", raw, caller, owner], "invalid call site")
            actual.append((caller, owner, offset, raw, name, target))
    require(actual == dispatch, "inconsistent managed dispatch order")


def reject(host, images, dll, out):
    image = dll.read_bytes()
    rows_in = (out / "cases.tsv").read_bytes().splitlines(keepends=True)

    def change(label, case, content=None, offset=0, replacement=0, status=5, loads=images, both=False):
        fixture = dll
        if content is not None:
            old = bytes.fromhex(content)
            require(image.count(old) == 1 and old[offset] != replacement, label + " fixture")
            if both:
                new = old.replace(bytes([old[offset]]), bytes([replacement]))
            else:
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

    # The Rune declaration shares a signature for both directions. Substitute
    # a different same-width value type in one position and in both positions.
    change("rune_result", "RuneUpper", "06 00 01 11 1D 11 1D", 4, 0x35)
    change("rune_input", "RuneLower", "06 00 01 11 1D 11 1D", 6, 0x35)
    change("rune_both", "RuneUpper", "06 00 01 11 1D 11 1D", 4, 0x35, both=True)
    change("char_result", "CharUpper", "04 00 01 03 03", 3, 7)
    change("char_input", "CharLower", "04 00 01 03 03", 4, 7)
    change("char_both", "CharLower", "04 00 01 03 03", 3, 7, both=True)
    change("char_instance", "CharUpper", "04 00 01 03 03", 1, 0x20)
    change("no_core", "RuneUpper", loads=images[:1])
    change("no_facade", "CharLower", loads=images[1:])
    change("no_loads", "RuneLower", loads=())


def culture_control(host, images, dll, out, table, control):
    primary = {r[1]: r[2:] for r in rows(table)}
    tr = {r[1]: r[2:] for r in rows(control)}
    require(primary["Current"] == primary["Invariant"] == tr["Invariant"], "invariant result changed")
    require(tr["Current"] == tr["Turkish"] != primary["Current"], "lost Turkish I difference")
    require(primary["NullCulture"] == ["4"] * 5 and "-1" not in primary["Shared"], "provider or table error")
    require(all(int(value) >= 0 for value in primary["Providers"]), "explicit culture mismatch")

    # NovaCLR already refuses named cultures at GetCultureInfo. The failure
    # must precede any casing call and preserve the host's result sentinel.
    selected = out / "turkish.tsv"
    selected.write_bytes(next(r for r in control.read_bytes().splitlines(keepends=True) if b"\tTurkish\t" in r))
    result = invoke(host, images, dll, selected, out, "turkish")
    log = result.stdout + result.stderr
    require(result.returncode == 1 and b"sentinel overwritten" not in log, "named culture accepted")
    for value, answer in zip((0, 1, -1, -2147483648, 2147483647), tr["Turkish"], strict=True):
        prefix = f"Entry::Turkish input={value} expected={answer} actual=-2147483648 status=5"
        require(log.count(prefix.encode("ascii")) == 1, "named culture result or status")
    require(not rows(out / "turkish.managed") and rows(out / "turkish.audit") == [
        ["Entry::Turkish", "IL_0005", "28", "0A000016", "Entry::Turkish", "06000014"],
        ["Entry::Turkish", "IL_0005", "1009A", "00000046", "Entry::Turkish", "06000014"],
    ] * 5, "unexpected named culture execution")


def run(host, runtime, out, source):
    images = framework(runtime)
    out.mkdir(parents=True)
    # Pin Roslyn and reference assemblies. The MemberRef and IL offset checks are compiler-specific.
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneCasing.dll"
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-deterministic+",
                    "-optimize+", "-langversion:14", "-target:exe", "-out:" + str(dll),
                    *["-r:" + str(refs / (n + ".dll")) for n in ("System.Runtime", "System.Console", "System.Memory")],
                    source], cwd=out, check=True, timeout=120)
    dll.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii")

    def oracle(invariant, *args):
        env = dict(os.environ, DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=invariant)
        ref = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", dll, *args],
                             cwd=out, check=True, capture_output=True, timeout=90, env=env)
        require(not ref.stderr, "reference runtime diagnostic")
        return ref.stdout

    table = out / "cases.tsv"
    table.write_bytes(oracle("1"))
    require(oracle("0") == table.read_bytes(), "default and invariant profiles differ for this fixture")
    control = out / "tr-TR.tsv"
    control.write_bytes(oracle("0", "tr-TR"))
    result = invoke(host, images, dll, table, out, "positive")
    require(result.returncode == 0 and not result.stderr and b"methods=13 rows=65 exceptions=0" in result.stdout,
            "unexpected casing result, see positive.log")
    check(dll, out)
    reject(host, images, dll, out)
    culture_control(host, images, dll, out, table, control)
    print("PASS Char and Rune casing, Unicode tables, signatures and culture boundaries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("RuneCasing.cs.in"), type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
