"""Check six Char classification predicates using both NovaCLR hosts.

python -B tests/compat/bcl_audit/char_predicates.py --hosts AFTER --runtime FX --out NEW
Use --legacy BEFORE and --prefer PREFERRED to also check both pre-removal phases.
Use char_utf16.py --predicate NAME --audit to check each complete code-unit domain.
Use --prior-indexed for hosts predating migration of the String overloads.
"""
import argparse
from contextlib import contextmanager
from pathlib import Path
import subprocess

from char_categories import UNITS as CATEGORY_UNITS
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_cases import ORACLE
from math_cases import choose
from indexed_category_events import indexed_events
from migration import require
from scalar_cases import framework


# Char definition, indexed definition, previous native operation, enum helper.
TARGETS = {
    "IsLetter": ("06000E38", "06000E5A", "0000000E", "06000E37"),
    "IsLetterOrDigit": ("06000E40", "06000E5B", "0000000F", "06000E3F"),
    "IsNumber": ("06000E5E", "06000E5F", "00000012", "06000E5D"),
    "IsPunctuation": ("06000E3E", "06000E60", "00000013", "06000E3D"),
    "IsSeparator": ("06000E63", "06000E64", "00000014", "06000E61"),
    "IsSymbol": ("06000E68", "06000E69", "00000017", "06000E67"),
}
UNITS = CATEGORY_UNITS + (
    9, 32, 33, 36, 43, 95, 126, 127, 128, 0xA0, 0xA3, 0xAB, 0xBD, 0x2014,
    0x2028, 0x2029, 0x20AC, 0x2605, 0x3000, 0x3001,
)


def predicate_events(entry, site, op, unit, client):
    """Predict exact IL edges for one code unit, including closed generic operands."""
    caller, il, raw = site
    root, _, _, check = TARGETS[op]
    char = "System.Char::"
    info = "System.Globalization.CharUnicodeInfo::"
    span = "System.ReadOnlySpan`1::"
    unsafe = "System.Runtime.CompilerServices.Unsafe::"
    outer = [entry, client, caller, il, raw, CORE, root, char + op]
    events = [outer + ["enter"]]

    def edge(parent, offset, child, name, operand=None):
        return [entry, CORE, parent, f"IL_{offset:04X}", operand or child, CORE, child, name]

    @contextmanager
    def call(*args):
        row = edge(*args)
        events.append(row + ["enter"])
        yield
        events.append(row + ["return"])

    def leaf(*args):
        row = edge(*args)
        events.extend([row + ["enter"], row + ["return"]])

    def service(*args):
        events.append(edge(*args) + ["service"])

    def latin_item(parent, start):
        leaf(parent, start, "06000E17", char + "get_Latin1CharInfo")
        with call(parent, start + 9, "06001CD9", span + "get_Item", "0A000275"):
            service("06001CD9", 0x16, "06008364", unsafe + "Add", "2B0004B3")

    def table(parent, start, ref, add, token, name):
        leaf(parent, start, token, info + "get_" + name)
        leaf(parent, ref, "06007BAF", "System.Runtime.InteropServices.MemoryMarshal::GetReference", "2B00015A")
        service(parent, add, "06008367", unsafe + "AddByteOffset", "2B000033")

    def unicode_category(offset):
        data, locate = "0600338E", "06003390"
        with call(root, offset, "06003389", info + "GetUnicodeCategory"):
            with call("06003389", 1, data, info + "GetUnicodeCategoryNoBoundsChecks"):
                with call(data, 1, locate, info + "GetCategoryCasingTableOffsetNoBoundsChecks"):
                    table(locate, 0, 5, 0x0F, "06003392", "CategoryCasingLevel1Index")
                    table(locate, 0x16, 0x1B, 0x2B, "06003393", "CategoryCasingLevel2Index")
                    service(locate, 0x38, "06008379", unsafe + "ReadUnaligned", "2B00022E")
                    table(locate, 0x40, 0x45, 0x53, "06003394", "CategoryCasingLevel3Index")
                table(data, 7, 0x0C, 0x12, "06003395", "CategoriesValues")

    def check_category(offset):
        with call(root, offset, check, char + "Check" + op[2:]):
            # CheckLetterOrDigit uses a category mask. The other predicates
            # use IsBetween(UnicodeCategory, UnicodeCategory, UnicodeCategory).
            if op != "IsLetterOrDigit":
                pos = {"IsLetter": 3, "IsNumber": 4}.get(op, 5)
                leaf(check, pos, "06000E36", char + "IsBetween")

    def latin_category(offset):
        with call(root, offset, "06000E1A", char + "GetLatin1UnicodeCategory"):
            latin_item("06000E1A", 0)

    if op == "IsLetter":
        leaf(root, 1, "06000E19", char + "IsAscii")
        if unit < 128:
            latin_item(root, 8)
        else:
            unicode_category(0x1F)
            check_category(0x24)
    else:
        with call(root, 1, "06000E18", char + "IsLatin1"):
            leaf("06000E18", 1, "06000E17", char + "get_Latin1CharInfo")
            leaf("06000E18", 9, "06001CDA", span + "get_Length", "0A000273")
        if op == "IsSeparator":
            if unit < 256:
                leaf(root, 9, "06000E62", char + "IsSeparatorLatin1")
            else:
                unicode_category(0x10)
                check_category(0x15)
        elif op == "IsNumber":
            if unit < 256:
                leaf(root, 9, "06000E19", char + "IsAscii")
                if unit < 128:
                    leaf(root, 0x15, "06000E35", char + "IsBetween")
                else:
                    latin_category(0x1C)
                    check_category(0x21)
            else:
                unicode_category(0x28)
                check_category(0x2D)
        else:
            if unit < 256:
                latin_category(0x11)
            else:
                unicode_category(9)
            check_category(0x16)
    return events + [outer + ["return"]]


def prepare(out):
    require(len(UNITS) == len(set(UNITS)) and len(UNITS) % len(INPUTS) == 0, "unit inventory")
    methods, batches = [], {}
    for op in TARGETS:
        for start in range(0, len(UNITS), len(INPUTS)):
            name = f"{op}_{start}"
            units = UNITS[start:start + len(INPUTS)]
            batches[name] = op, units
            value = choose(list(map(str, units)))
            methods.append(f"    public static int {name}(int x) => char.{op}((char)({value})) ? 1 : 0;")
        name = op + "_String"
        batches[name] = op, None
        methods.append(f'    public static int {name}(int x) => char.{op}("a7 \\u20ac", x & 3) ? 1 : 0;')
    calls = [f"        Row(nameof({name}), {name});" for name in batches]
    code = "\n".join(["using System;", "public static class Entry", "{", *methods, ORACLE, *calls, "    }", "}"])
    caller = build(out / "caller", "CharPredicates", code, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=120, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    path, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(path)) == CORE, "reference CoreLib mismatch")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    rows, sites = {}, {}
    for name, record, site in zip(batches, proc.stdout.decode("ascii").splitlines(), metadata, strict=True):
        owner, member, *values = record.split("\t")
        require((owner, member) == ("Entry", name) and len(values) == len(INPUTS) and set(values) <= {"0", "1"},
                f"wrong reference row {name}")
        rows[name] = list(map(int, values))
        key, method, il, raw, token, target, sig = site.split("\t")
        op, units = batches[name]
        require(key == name and target == "System.Char::" + op and raw.startswith("0A"), "method mismatch")
        expected = (TARGETS[op][0], "00010203") if units else (TARGETS[op][1], "0002020E08")
        require((token, sig) == expected, "overload mismatch")
        sites[name] = method, il, raw
    return caller, rows, sites, batches


def verify(hosts, runtime, out, prefer=None, legacy=None, prior_indexed=False):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites, batches = prepare(out)
    runs = [(root, phase) for root, phase in ((legacy, "legacy"), (prefer, "prefer"), (hosts, "removed"))
            if root]
    paths = [caller, *fx, Path(__file__)]
    for root, _ in runs:
        paths.extend(root / exe for exe in ("priority_plain.exe", "bcl_audit_host.exe"))
    hashes = {path: digest(path) for path in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.parent.name}/{p.name}\n" for p, h in hashes.items()),
                                       encoding="utf8")
    for root, phase in runs:
        for label, images in (("full", fx), ("no-core", fx[:1]), ("no-facade", fx[1:]),
                              ("absent", []), ("restored", fx[::-1])):
            if phase == "legacy" and label != "full":
                continue
            stage = phase + "-" + label
            actual, dispatch, managed = invoke(root, out, stage, images, caller, rows)
            expected, events = [], []
            for name, values in rows.items():
                op, units = batches[name]
                route = "legacy"
                if (units and phase != "legacy") or (not units and phase == "removed" and not prior_indexed):
                    if len(images) == 2:
                        route = "managed"
                    elif phase == "removed" or label == "no-core":
                        route = "reject"
                method, il, raw = sites[name]
                entry = "Entry::" + name
                token, indexed, handler, _ = TARGETS[op]
                if not units:
                    token = indexed
                if route != "reject":
                    outcome = (["System.Char::" + op, il, "20000", token, entry, method] if route == "managed"
                               else [entry, il, "1005E", handler, entry, method])
                    expected.extend([[entry, il, "28", raw, entry, method], outcome] * len(INPUTS))
                if route == "managed":
                    if units:
                        for unit in units:
                            events.extend(predicate_events(entry, sites[name], op, unit, hashes[caller]))
                    else:
                        source = "a7 \u20ac"
                        site = method, il, raw, token, "System.Char::" + op
                        for x in INPUTS:
                            unit = ord(source[x & 3])
                            scalar = predicate_events(entry, sites[name], op, unit, hashes[caller])
                            events.extend(indexed_events(entry, site, op, unit, hashes[caller], scalar,
                                                         last=(x & 3) == len(source) - 1))
                for x, want in zip(INPUTS, answers(name, values, route), strict=True):
                    require(actual[name, x] == want, f"{stage}/{name}/{x} {actual[name,x]} != {want}")
            frames = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
            require(dispatch == expected and frames == events, stage + " event mismatch")
            print("PASS", stage, len(actual), "dispatch", len(dispatch), "events", len(frames), flush=True)
    require(all(digest(path) == h for path, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--prefer", type=Path)
    parser.add_argument("--legacy", type=Path)
    parser.add_argument("--prior-indexed", action="store_true")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(),
           options.prefer and options.prefer.resolve(), options.legacy and options.legacy.resolve(),
           options.prior_indexed)
