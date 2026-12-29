"""TASK-034. Check Char whitespace and control results and their distinct execution paths.

python -B tests/compat/bcl_audit/char_whitespace.py --hosts HOSTS --runtime FX --out NEW [--phase legacy|prefer|removed]
Add --indexed legacy for the batch 25 hosts with only the single-unit overload migrated.
Windows x64, SDK 10.0.403, runtime 10.0.14, priority_plain and bcl_audit_host.
Exit 0 requires matching per-unit values, ABI statuses, dispatch and managed frames.
"""
import argparse
from pathlib import Path
import subprocess

from char_cases import TARGETS, accessor_events, indexed_prefix, witness
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_cases import ORACLE
from math_cases import choose
from migration import require
from scalar_cases import framework


# Latin-1, space/line/paragraph separators and neighbors, format marks,
# surrogate boundaries, private use, BOM and noncharacters. One UTF-16 unit per call.
UNITS = (
    *range(0x102), 0x167F, 0x1680, 0x1681, 0x180D, 0x180E, 0x180F,
    *range(0x1FFF, 0x200C), 0x200D, 0x200E, 0x200F,
    *range(0x2027, 0x202B), 0x202E, 0x202F, 0x2030,
    *range(0x205E, 0x2061), 0x2FFF, 0x3000, 0x3001,
    0xD7FF, 0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xE000,
    0xFEFE, 0xFEFF, 0xFF00, 0xFFFD, 0xFFFE, 0xFFFF,
)
TOKENS = {"IsControl": TARGETS["IsControl"][0], "IsWhiteSpace": "06000E3A"}
# Verify that the boundary corpus includes every positive UTF-16 unit on the locked
# reference runtime. The NovaCLR hosts run only the selected boundary cases.
COVERAGE = r"""
        for (int i = 0; i <= char.MaxValue; ++i)
        {
            char c = (char)i;
            if (char.IsControl(c)) Console.WriteLine($"IsControl\t{i}");
            if (char.IsWhiteSpace(c)) Console.WriteLine($"IsWhiteSpace\t{i}");
        }
"""


def prepare(out):
    require(len(UNITS) == len(set(UNITS)) and len(UNITS) % len(INPUTS) == 0, "unit inventory")
    methods, checks, batches = [], [], {}
    for op in TOKENS:
        for start in range(0, len(UNITS), len(INPUTS)):
            name = f"Direct_{op}_{start}"
            units = UNITS[start:start + len(INPUTS)]
            batches[name] = op, units
            value = choose(list(map(str, units)))
            methods.append(f"    public static int {name}(int x) => char.{op}((char)({value})) ? 1 : 0;")
            checks.append(f"        Row(nameof({name}), {name});")
    # Preserve the original C# fixture's escaped backslashes (literal t and u).
    batches["StringNeighbor"] = "String", tuple(ord(r"X \t\u3000Z"[x & 3]) for x in INPUTS)
    methods.append(r'    public static int StringNeighbor(int x) => char.IsWhiteSpace("X \\t\\u3000Z", x & 3) ? 1 : 0;')
    checks.append("        Row(nameof(StringNeighbor), StringNeighbor);")
    code = "\n".join(["using System;", "public static class Entry", "{", *methods,
                      ORACLE, *checks, COVERAGE, "    }", "}"])
    caller = build(out / "caller", "CharWhitespace", code, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    core, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core)) == CORE, "reference CoreLib drift")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    lines = proc.stdout.decode("ascii").splitlines()
    rows, sites, positives = {}, {}, []
    for name, record, site in zip(batches, lines[:len(batches)], metadata, strict=True):
        op, units = batches[name]
        owner, method, *values = record.split("\t")
        require((owner, method) == ("Entry", name) and len(values) == len(INPUTS)
                and set(values) <= {"0", "1"}, f"invalid oracle row {name}")
        rows[name] = list(map(int, values))
        key, method_id, il, raw, token, target, sig = site.split("\t")
        if op == "String":
            require((key, target, sig) == (name, "System.Char::IsWhiteSpace", "0002020E08")
                    and token == "06000E6B", "wrong adjacent overload")
        else:
            positives.extend((op, unit) for unit, result in zip(units, rows[name]) if result)
            require((key, token, target, sig) == (name, TOKENS[op], "System.Char::" + op, "00010203"),
                    f"wrong call site {site}")
        sites[name] = [[method_id, il, raw, token, target, sig]]
    all_positive = [(op, int(unit)) for op, unit in (line.split("\t") for line in lines[len(batches):])]
    require(sorted(positives) == sorted(all_positive), "missing positive UTF-16 units")
    return caller, rows, sites, batches



def whitespace_events(entry, method, il, raw, client, unit):
    """Replay the expected reference IL edges with each original raw operand."""
    events = []
    char = "System.Char::"
    info = "System.Globalization.CharUnicodeInfo::"
    span = "System.ReadOnlySpan`1::"
    unsafe = "System.Runtime.CompilerServices.Unsafe::"
    root = "06000E3A"

    def frame(source, offset, target, name, operand=None, action="both"):
        row = [entry, CORE, source, f"IL_{offset:04X}", operand or target, CORE, target, name]
        actions = ["enter", "return"] if action == "both" else [action]
        events.extend(row + [event] for event in actions)

    def table(source, getter, name, start, reference, add):
        frame(source, start, getter, info + "get_" + name)
        frame(source, reference, "06007BAF", "System.Runtime.InteropServices.MemoryMarshal::GetReference",
              "2B00015A")
        frame(source, add, "06008367", unsafe + "AddByteOffset", "2B000033", "service")

    outer = [entry, client, method, il, raw, CORE, root, char + "IsWhiteSpace"]
    events.append(outer + ["enter"])
    latin = "06000E18"
    frame(root, 1, latin, char + "IsLatin1", action="enter")
    frame(latin, 1, "06000E17", char + "get_Latin1CharInfo")
    frame(latin, 9, "06001CDA", span + "get_Length", "0A000273")
    frame(root, 1, latin, char + "IsLatin1", action="return")
    if unit < 256:
        leaf = "06000E39"
        frame(root, 9, leaf, char + "IsWhiteSpaceLatin1", action="enter")
        frame(leaf, 0, "06000E17", char + "get_Latin1CharInfo")
        frame(leaf, 9, "06001CD9", span + "get_Item", "0A000275", "enter")
        frame("06001CD9", 0x16, "06008364", unsafe + "Add", "2B0004B3", "service")
        frame(leaf, 9, "06001CD9", span + "get_Item", "0A000275", "return")
        frame(root, 9, leaf, char + "IsWhiteSpaceLatin1", action="return")
    else:
        leaf, offset = "0600337F", "06003390"
        locate = info + "GetCategoryCasingTableOffsetNoBoundsChecks"
        frame(root, 0x10, leaf, info + "GetIsWhiteSpace", action="enter")
        frame(leaf, 1, offset, locate, action="enter")
        table(offset, "06003392", "CategoryCasingLevel1Index", 0, 5, 0x0F)
        table(offset, "06003393", "CategoryCasingLevel2Index", 0x16, 0x1B, 0x2B)
        frame(offset, 0x38, "06008379", unsafe + "ReadUnaligned", "2B00022E", "service")
        table(offset, "06003394", "CategoryCasingLevel3Index", 0x40, 0x45, 0x53)
        frame(leaf, 1, offset, locate, action="return")
        table(leaf, "06003395", "CategoriesValues", 7, 0x0C, 0x12)
        frame(root, 0x10, leaf, info + "GetIsWhiteSpace", action="return")
    events.append(outer + ["return"])
    return events


def indexed_events(entry, method, il, raw, client, unit, error=None):
    root = "06000E6B"
    events = indexed_prefix(entry, method, il, raw, client, "IsWhiteSpace", root, error)
    if error:
        require(unit is None, "invalid exception case")
        return events
    events.extend(accessor_events(entry, root, "IL_001C", "060009E1", CORE, "060009E1"))
    events.extend(whitespace_events(entry, root, "IL_0021", "06000E3A", CORE, unit))
    return events + [events[0][:-1] + ["return"]]


def wrong_extent(hosts, out, fx, caller, rows):
    original = fx[1].read_bytes()
    getter = bytes.fromhex("7F532500042000010000735600000A2A")
    require(original.count(getter) == 1, "Latin1 getter drift")
    damaged = out / "bad-extent" / fx[1].name
    damaged.parent.mkdir()
    damaged.write_bytes(original.replace(getter, getter[:6] + b"\x01" + getter[7:]))
    probes = {name: rows[name] for name in ("Direct_IsWhiteSpace_0", "Direct_IsWhiteSpace_300")}
    got, dispatch, events = invoke(hosts, out, "bad-extent", [fx[0], damaged], caller, probes)
    require(not dispatch and not events.read_bytes(), "bad extent reached a body")
    require(all(result == (-2147483648, 3) for result in got.values()), "accepted bad byte extent")
    print("PASS invalid extent", len(got), flush=True)


def verify(hosts, runtime, out, phase, indexed=None):
    if indexed is None:
        indexed = "removed" if phase == "removed" else "legacy"
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites, batches = prepare(out)
    paths = [caller, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii")
    for label, images in (("full", fx), ("no-core", fx[:1]), ("no-facade", fx[1:]),
                          ("absent", []), ("restored", fx[::-1])):
        if label == "restored" and phase != "legacy":
            wrong_extent(hosts, out, fx, caller, rows)
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
        expected, events = [], []
        for name, values in rows.items():
            op, units = batches[name]
            if op == "IsControl":
                route = "managed" if len(images) == 2 else "reject"
                pairs, frames = witness(name, route, sites, hashes[caller], None)
                expected.extend(pairs)
                events.extend(frames)
            else:
                route = "legacy"
                migration = indexed if op == "String" else phase
                if migration != "legacy":
                    if len(images) == 2:
                        route = "managed"
                    elif migration == "removed" or label == "no-core":
                        route = "reject"
                method, il, raw, token, target, _ = sites[name][0]
                entry = "Entry::" + name
                if route == "legacy":
                    expected.extend([[entry, il, "28", raw, entry, method],
                                     [entry, il, "1005E", "00000019", entry, method]] * len(INPUTS))
                elif route == "managed":
                    expected.extend([[entry, il, "28", raw, entry, method],
                                     [target, il, "20000", token, entry, method]] * len(INPUTS))
                    generate = indexed_events if op == "String" else whitespace_events
                    for unit in units:
                        events.extend(generate(entry, method, il, raw, hashes[caller], unit))
            for x, unit, want in zip(INPUTS, units, answers(name, values, route), strict=True):
                got = actual[name, x]
                require(got == want, f"{label}/{op} U+{unit:04X} expected {want}, got {got}")
        frames = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        require(dispatch == expected, label + " dispatch mismatch")
        require(frames == events, label + " managed trace mismatch")
        print("PASS", label, len(actual), "dispatch", len(dispatch), "events", len(frames), flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("legacy", "prefer", "removed"), default="removed")
    parser.add_argument("--indexed", choices=("legacy", "prefer", "removed"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase, args.indexed)
