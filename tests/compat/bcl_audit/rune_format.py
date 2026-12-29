"""TASK-041. Rune formatting through boxed interfaces and direct UTF-8 writes.

Use --host bcl_audit_host.exe --plain priority_plain.exe --runtime FX --out NEW
[--source RuneFormat.cs.in] with Windows x64 SDK 10.0.403 and .NET 10.0.14.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import sys

from decimal_cases import CORE, digest
from migration import ROOT, require
from rune_utf16_decode import invoke, rows
from scalar_cases import framework

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events


RUNE = "System.Text.Rune::"
METHODS = {
    "4AE2": (0x0C, "System.IUtf8SpanFormattable.TryFormat"),
    "4AE1": (0x10, "System.ISpanFormattable.TryFormat"),
    "4AD7": (0x14, "EncodeToUtf8"),
    "4AEC": (0x1E, "TryEncodeToUtf8"),
}
WIDTHS = [1, 2, 3, 4, 4]
EMPTY = [0] * 5
# Call sites in the independent C# fixture. Counts refer to Span<T>.get_Item
# in the original writer, in input order. Short destinations must never index.
SITES = {
    ("Bytes", 2, 0x62, "4AE2"): WIDTHS,
    ("Chars", 3, 0x3F, "4AE1"): [1, 1, 1, 2, 2],
    ("Rejected", 5, 0x7F, "4AE2"): EMPTY,
    ("Written", 5, 0x7F, "4AE2"): EMPTY,
    ("Written", 5, 0xB6, "4AE2"): WIDTHS,
    ("Retried", 5, 0x7F, "4AE2"): EMPTY,
    ("Retried", 5, 0xB6, "4AE2"): WIDTHS,
    ("Retried", 5, 0xED, "4AE2"): EMPTY,
    ("Retried", 5, 0x10A, "4AD7"): EMPTY,
    ("Pairs", 10, 0xD7, "4AE2"): [4, 4, 1, 1, 1],
    ("Decode", 11, 0x88, "4AE2"): [1, 4, 3, 3, 3],
    ("Empty", 12, 0x26, "4AE2"): EMPTY,
    ("Short16", 13, 0x62, "4AE1"): EMPTY,
    ("Direct", 14, 0x77, "4AEC"): EMPTY,
    ("Direct", 14, 0x9F, "4AE2"): [1, 2, 3, 3, 3],
    ("Direct", 14, 0xD7, "4AD7"): [1, 2, 3, 3, 3],
    ("Mixed", 15, 0x4A, "4AE2"): [1, 2, 4],
    ("BadSlice", 17, 0x87, "4AE2"): EMPTY,
    ("Collected", 18, 0x5A, "4AE2"): WIDTHS,
    ("Collected", 18, 0x81, "4AE2"): EMPTY,
    ("Forwarded", 19, 0x27, "4AE2"): [1, 2, 3, 0, 0],
}


def snapshots(out):
    table = rows(out / "cases.tsv")
    require(len(table) == 18 and all(row[0] == "Entry" and len(row) == 7 for row in table), "fixture")
    values = {method: list(map(int, cells)) for _, method, *cells in table}
    require(len(values) == len(table), "duplicate cases")
    phases = ("Before", "Rejected", "Written", "Retried")
    data = {key: [(n & 0xffffffff).to_bytes(4, "little").hex() for n in values[key]] for key in phases}
    require(data["Before"] == data["Rejected"] == ["22334455"] * 5, "partial short write")
    require(data["Written"] == data["Retried"] ==
            ["7f334455", "c2804455", "ed9fbf55", "f0908080", "f48fbfbf"], "post-failure write")
    require(values["Forwarded"] == [1, 2, 3, 13, 13], "forwarded out count")
    require(values["Pairs"] == [0x4010000, 0x410ffff, 0x1000000, 0x1000000, 0x1000000], "surrogate pair")
    decoded = [(n >> 28, (n >> 24) & 15, (n >> 21) & 7, n & 0x1fffff) for n in values["Decode"]]
    require(decoded == [(0, 1, 1, 65), (0, 2, 4, 0x1F680), (3, 1, 3, 0xFFFD),
                        (2, 1, 3, 0xFFFD), (3, 1, 3, 0xFFFD)], "decode status and extent")
    (out / "snapshots.tsv").write_text("".join("\t".join([key, *data[key]]) + "\n" for key in phases),
                                       encoding="ascii")


def writer(frame, target):
    # Follow the interface body into the public encoder and its static writer.
    wide = target == "4AE1"
    name = RUNE + ("TryEncodeToUtf16" if wide else "TryEncodeToUtf8")
    route = [] if target == "4AEC" else [
        ("IL_0004" if target == "4AD7" else "IL_0003", "06004AEA" if wide else "06004AEC")]
    route.append(("IL_0008", "06004AEB" if wide else "06004AED"))
    for site, token in route:
        expected = (frame.row[0], CORE, frame.row[6], site, token, CORE, token, name)
        child = frame.children[0] if frame.children else None
        require(isinstance(child, LinkedFrame) and child.row == expected and child.outcome == "return",
                "missing managed Rune encoder")
        require(len(frame.children) == (2 if frame.outcome == "unwind" else 1), "unexpected encoder edge")
        frame = child
    return sum(event.event == "enter" and event.row[6:] == ("06001E79", "System.Span`1::get_Item")
               for event in frame.events())


def check(dll, out):
    snapshots(out)
    app = digest(dll)
    expected = {}
    for (caller, owner, offset, target), counts in SITES.items():
        ref, name = METHODS[target]
        expected[("Entry::" + caller, app, f"06{owner:06X}", f"IL_{offset:04X}", f"0A{ref:06X}",
                  CORE, "0600" + target, RUNE + name)] = counts
    observed, calls, services, failures = defaultdict(list), [], Counter(), Counter()
    managed = rows(out / "positive.managed")
    for frame in parse_events(managed):
        require(isinstance(frame, LinkedFrame) and frame.row[1] == app and frame.row[5] == CORE, "managed root")
        for event in frame.events():
            require(event.row[5] == CORE, "unexpected module")
            if event.event == "service":
                services[event.row[6:]] += 1
            if event.event in ("throw", "unwind"):
                failures[event.row[6], event.event] += 1
        entry, _, owner, site, ref, _, method, name = frame.row
        if method[4:] not in METHODS:
            continue
        require(frame.row in expected, "unexpected Rune writer")
        observed[frame.row].append(writer(frame, method[4:]))
        failed = entry == "Entry::Retried" and method == "06004AD7"
        require(frame.outcome == ("unwind" if failed else "return"), "encoder outcome")
        calls.append((entry, owner, site, ref, name, "20001" if failed else "20000", method))
    require(observed == expected, "missing method or wrong span indexing")
    require(services == {("06008364", "System.Runtime.CompilerServices.Unsafe::Add"): 578,
                         ("06001F56", "System.SR::GetResourceString"): 5,
                         ("06000C8A", "System.ArgumentException::.ctor"): 5,
                         ("06000C9E", "System.ArgumentOutOfRangeException::.ctor"): 5}, "service boundary")
    require(failures == {(token, event): 5 for token in ("0600244A", "0600244B", "06004AD7", "06001E8C")
                         for event in (("throw", "unwind") if token.startswith("060024") else ("unwind",))},
            "short destination or range exception")
    audit = rows(out / "positive.audit")
    actual, mixed, numbers = [], [], Counter()
    for i, (name, site, route, token, entry, owner) in enumerate(audit):
        require(route != "10082", "native Rune dispatch")
        if route == "100AA":
            numbers[entry, owner, site, token] += 1
        if entry == "Entry::Mixed" and site == "IL_004A" and route != "6F":
            mixed.append(route)
        if route not in ("20000", "20001") or token[4:] not in METHODS:
            continue
        raw, _ = METHODS[token[4:]]
        opcode = "6F" if token in ("06004AE1", "06004AE2") else "28"
        caller = {"06000005": "Entry::Capture", "06000013": "Entry::Forward"}.get(owner, entry)
        operand = f"0A{raw:06X}"
        require(i and audit[i - 1] == [caller, site, opcode, operand, entry, owner], "writer call site")
        actual.append((entry, owner, site, operand, name, route, token))
    require(actual == calls, "dispatch and managed frames disagree")
    require(mixed == ["20000", "20000", "100AA", "100AA", "20000"], "shared callvirt order")
    require(numbers == {("Entry::Number", "06000004", "IL_002B", "0000000B"): 5,
                        ("Entry::Number", "06000004", "IL_005F", "0000000B"): 5,
                        ("Entry::Mixed", "0600000F", "IL_004A", "0000000B"): 2}, "integer dispatch")


def reject(host, images, dll, out):
    image = dll.read_bytes()
    table = (out / "cases.tsv").read_bytes().splitlines(keepends=True)

    def negative(label, method, pattern="", index=0, replacement=0, status=5, loads=images, core=False):
        selected = out / (label + ".tsv")
        selected.write_bytes(next(line for line in table if line.split(b"\t")[1] == method.encode("ascii")))
        fixture = dll
        if pattern:
            source = images[1].read_bytes() if core else image
            old = bytes.fromhex(pattern)
            require(source.count(old) == 1 and old[index] != replacement, label + " fixture")
            new = old[:index] + bytes([replacement]) + old[index + 1:]
            changed = out / (label + ".dll")
            changed.write_bytes(source.replace(old, new))
            if core:
                loads = (images[0], changed)
            else:
                fixture = changed
        result = invoke(host, loads, fixture, selected, out, label)
        log = result.stdout + result.stderr
        audit = rows(out / (label + ".audit"))
        managed = rows(out / (label + ".managed"))
        require(result.returncode == 1 and b"sentinel overwritten" not in log and not audit and not managed,
                label + " entered execution")
        for value, answer in zip((0, 1, -1, -2147483648, 2147483647), rows(selected)[0][2:], strict=True):
            sentinel = 2147483647 if int(answer) == -2147483648 else -2147483648
            line = f"Entry::{method} input={value} expected={answer} actual={sentinel} status={status}"
            require(log.splitlines().count(line.encode("ascii")) == 1, label + " status or output")

    # MemberRef TryFormat and the two distinct generic span TypeRefs.
    sig = "11 20 04 02 15 11 21 01 05 10 08 15 11 25 01 03 12 49"
    negative("signed_byte", "Bytes", sig, 8, 4)
    negative("wrong_span", "Bytes", sig, 6, 0x25)
    negative("count_type", "Bytes", sig, 10, 9)
    negative("format_span", "Bytes", sig, 13, 0x21)
    negative("format_unit", "Bytes", sig, 15, 5)
    negative("provider", "Bytes", sig, 17, 0x1D)
    negative("out_slot", "Empty", "08 12 00 12 03 FE 15 02 00 00 1B 09 14 6F 0C 00 00 0A", 2, 1, 3)
    negative("direct", "Empty", "08 12 00 12 03 FE 15 02 00 00 1B 09 14 6F 0C 00 00 0A", 13, 0x28, 3)
    negative("not_convertible", "Collected", "07 08 12 31 15 11 21 01 05 08 08 11 1D 08 08 15 11 25 01 03", 3, 0x3D)
    negative("no_core", "Bytes", loads=images[:1])
    negative("no_facade", "Bytes", loads=images[1:])
    negative("no_images", "Bytes", loads=())
    # Mutate only private copies of the pinned CoreLib. Swap the Rune MethodImpl
    # body or slot with UTF-16, then redirect the actual IL to the other writer.
    negative("wrong_body", "Bytes", "F8 04 C4 95 00 00 B8 31 00 00", 2, 0xC2, core=True)
    negative("wrong_declaration", "Bytes", "F8 04 C4 95 00 00 B8 31 00 00", 6, 0xAA, core=True)
    negative("wrong_writer", "Bytes", "02 03 04 28 EC 4A 00 06 2A", 4, 0xEA, core=True)


def run(host, plain, runtime, out, source):
    images = framework(runtime)
    out.mkdir(parents=True)
    # Pin Roslyn and reference assemblies. The MemberRef and IL offset checks are compiler-specific.
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneFormat.dll"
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
    normal = subprocess.run([plain, *[arg for image in images for arg in ("--load", image)], dll, table],
                            cwd=out, capture_output=True, timeout=240)
    (out / "plain.log").write_bytes(normal.stdout + normal.stderr)
    require(result.returncode == normal.returncode == 0 and not result.stderr and not normal.stderr and
            normal.stdout == result.stdout and b"methods=18 rows=90 exceptions=0" in result.stdout,
            "unexpected Rune result, see positive.log and plain.log")
    check(dll, out)
    reject(host, images, dll, out)
    print("PASS 90 Rune and integer inputs, UTF-8 snapshots and 15 rejection groups")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "plain", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("RuneFormat.cs.in"), type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.plain.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
