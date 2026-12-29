"""TASK-041. Original UTF-8 Rune decoders on Windows x64 and .NET 10.0.14.

Use --host bcl_audit_host.exe --runtime FX --out NEW [--source RuneUtf8.cs.in].
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, digest
from migration import require
from rune_utf16_decode import invoke, rows
from scalar_cases import framework


# Caller, MethodDef, call offset, direction. Built by SDK 10.0.403.
SITES = []
for i, (case, site) in enumerate([
    ("Widths", 0xB6), ("Boundaries", 0xC8), ("Truncated", 0xA9), ("Incomplete", 0xA1),
    ("NonScalar", 0xDC), ("Broken", 0xB0), ("Surplus", 0xF4), ("Tail", 0x109),
]):
    SITES += [(case, i * 2 + 1, site, False), (case + "Last", i * 2 + 2, site, True)]
SITES += [("StackBytes", 17, 0x8A, True), ("StackBytes", 17, 0xB8, False),
          ("Empty", 18, 0x23, False), ("Empty", 18, 0x3D, True),
          ("OnlyFront", 19, 0x0F, False), ("OnlyLast", 20, 0x0F, True)]
NAMES = {"4AD3": "DecodeFromUtf8", "4AD5": "DecodeLastFromUtf8"}


def check(dll, out):
    table = rows(out / "cases.tsv")
    require([r[1] for r in table] == list(dict.fromkeys(s[0] for s in SITES)) and
            all(len(r) == 7 and r[0] == "Entry" for r in table), "unexpected reference cases")
    values = {name: [(v >> 24, (v >> 21) & 7, v & 0x1fffff) for v in map(int, samples)]
              for _, name, *samples in table}
    require(values["Truncated"] == values["TruncatedLast"] ==
            [(2, n, 0xfffd) for n in range(4)] + [(0, 4, 0x1f680)], "short prefix status")
    require(values["Broken"][-2:] == [(3, 2, 0xfffd), (3, 3, 0xfffd)] and
            values["BrokenLast"][-2:] == [(0, 1, 0x41)] * 2, "maximal invalid prefix")
    require(values["NonScalar"] == values["SurplusLast"] == [(3, 1, 0xfffd)] * 5,
            "overlong, surrogate, out of range or trailing continuation")
    app = digest(dll)
    expected = Counter()
    for caller, owner, offset, reverse in SITES:
        raw, target = ("0A00000B", "4AD5") if reverse else ("0A000009", "4AD3")
        key = (f"Entry::{caller}", app, f"06{owner:06X}", f"IL_{offset:04X}", raw,
               CORE, "0600" + target, "System.Text.Rune::" + NAMES[target])
        expected[key + ("enter",)] += 5
        expected[key + ("return",)] += 5

    roots, calls, stack, dispatch = Counter(), Counter(), [], []
    offsets = Counter()
    for row in rows(out / "positive.managed"):
        caller, source, owner, offset, raw, dest, target, name, action = row
        require(dest == CORE and source in (CORE, app), "unexpected caller or callee module")
        if source == app and target[4:] in NAMES:
            roots[tuple(row)] += 1
            if action == "return":
                dispatch.append((caller, owner, offset, raw, name, "20000", target))
        if action == "return":
            require(stack and stack.pop() == row[:-1], "unbalanced call or exception")
            continue
        if stack:
            require(source == CORE and caller == stack[-1][0] and owner == stack[-1][6], "nested caller")
            calls[owner, raw, target, action] += 1
            offsets[owner, offset, target, action] += 1
        else:
            require(source == app, "unexpected root")
        if action == "enter":
            stack.append(row[:-1])
        else:
            require(action == "service" and target == "06008364" and
                    name == "System.Runtime.CompilerServices.Unsafe::Add",
                    "unexpected Rune boundary")
    require(not stack and roots == expected, "original Rune sites")
    # Match both call sites in the backwards decoder. At the first the
    # original out parameters are forwarded, at the second locals are used.
    for offset, target, count in [(0x44, "1CE9", 6), (0x4B, "4AD3", 6),
                                  (0x90, "1CE9", 28), (0x9C, "4AD3", 28)]:
        require(offsets["06004AD5", f"IL_{offset:04X}", "0600" + target, "enter"] == count,
                "unexpected UTF-8 suffix site")
    for owner, raw, target, n in [
        ("4AD3", "0A001082", "1CDB", 89), ("4AD3", "0A000275", "1CD9", 165),
        ("4AD3", "0A000273", "1CDA", 108), ("4AD3", "06004B6F", "4B6F", 77),
        ("4AD3", "06004B72", "4B72", 177), ("4AD3", "06004AEF", "4AEF", 39),
        ("4AD3", "06004ACC", "4ACC", 50), ("4AD5", "0A000273", "1CDA", 201),
        ("4AD5", "0A000275", "1CD9", 105), ("4AD5", "06004B6F", "4B6F", 43),
        ("4AD5", "06004AEF", "4AEF", 5), ("4AD5", "06004ACC", "4ACC", 24),
        ("4AD5", "0A00009C", "1CE9", 34), ("4AD5", "06004AD3", "4AD3", 34),
        ("1CE9", "0A000819", "1CD8", 34),
    ]:
        require(calls["0600" + owner, raw, "0600" + target, "enter"] == n, owner + " -> " + target)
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
    cases = (out / "cases.tsv").read_bytes().splitlines(keepends=True)

    def invalid(label, old=None, new=None, method=b"Widths", dependencies=images, status=5):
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
        if method.startswith(b"Only"):
            require(log.count(b"IL_000F:") == 5, "rejected outside decoder call")
        require(not rows(out / (label + ".audit")) and not rows(out / (label + ".managed")),
                label + " executed")

    # The caller's coded TypeRefs are 0x35 OperationStatus, 0x1d ReadOnlySpan and 0x21 Rune.
    sig = bytes.fromhex("0E 00 03 11 35 15 11 1D 01 05 10 11 21 10 08")
    for label, pos, value in [("status", 4, 0x21), ("view", 7, 0x21), ("signed", 9, 4),
                              ("rune", 12, 0x35), ("count", 14, 9)]:
        invalid(label, sig, sig[:pos] + bytes([value]) + sig[pos + 1:])
    # In Empty, pass the same address for both out parameters in each direction.
    for label, token in [("alias_front", 9), ("alias_last", 11)]:
        original = bytes.fromhex(f"12 01 12 02 28 {token:02X} 00 00 0A")
        invalid(label, original, original[:3] + b"\x01" + original[4:], method=b"Empty", status=3)
    invalid("no_core", dependencies=images[:1], method=b"OnlyFront")
    invalid("no_facade", dependencies=images[1:], method=b"OnlyLast")
    invalid("no_front", dependencies=(), method=b"OnlyFront")
    invalid("no_last", dependencies=(), method=b"OnlyLast")


def run(host, runtime, out, source):
    images = framework(runtime)
    out.mkdir(parents=True)
    # Pin Roslyn and reference assemblies. The MemberRef and IL offset checks are compiler-specific.
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneUtf8.dll"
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
    require(result.returncode == 0 and not result.stderr and b"methods=20 rows=100 exceptions=0" in result.stdout,
            "unexpected Rune result, see positive.log")
    check(dll, out)
    reject(host, images, dll, out)
    print("PASS Rune UTF-8 decoder IL, array and stack reads, forward and reverse statuses and 11 rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("RuneUtf8.cs.in"), type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
