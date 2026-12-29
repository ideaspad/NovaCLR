"""Check the original Char.IsDigit/IsUpper/IsLower(char) paths and String neighbors.

python -B tests/compat/bcl_audit/char_categories.py --hosts AFTER --runtime FX --out NEW
Optional --legacy checks the prior hosts and --prefer checks the original IL
before retiring the old scalar binding. Both compare the same caller and rows.
Use --prior-indexed for hosts predating migration of the String overloads.
"""
import argparse
from pathlib import Path
import subprocess

from char_whitespace import whitespace_events
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_cases import ORACLE
from math_cases import choose
from indexed_category_events import indexed_events
from migration import require
from scalar_cases import framework

TARGETS = {"IsDigit": ("06000E34", 12), "IsUpper": ("06000E3B", 24), "IsLower": ("06000E3C", 17)}
STRING = {"IsDigit": "06000E59", "IsUpper": "06000E6A", "IsLower": "06000E5C"}
UNITS = (
    0, 0x2F, 0x30, 0x39, 0x3A, 0x40, 0x41, 0x5A, 0x5B, 0x60,
    0x61, 0x7A, 0x7B, 0xB2, 0xB5, 0xC0, 0xDF, 0xE9, 0xFF, 0x100,
    0x101, 0x130, 0x131, 0x1C5, 0x3A3, 0x3C2, 0x3C3, 0x410, 0x44F, 0x65F,
    0x660, 0x669, 0x66A, 0x6F1, 0x966, 0x2165, 0x4E2D, 0xD7FF, 0xD800, 0xDBFF,
    0xDC00, 0xDFFF, 0xE000, 0xFF10, 0xFF19, 0xFF1A, 0xFF21, 0xFF41, 0xFFFE, 0xFFFF,
)


def prepare(out):
    require(len(UNITS) == len(set(UNITS)) and len(UNITS) % len(INPUTS) == 0, "unit inventory")
    methods, calls, batches = [], [], {}
    for op in TARGETS:
        for start in range(0, len(UNITS), len(INPUTS)):
            name = f"{op}_{start}"
            part = UNITS[start:start + len(INPUTS)]
            batches[name] = op, part
            value = choose(list(map(str, part)))
            methods.append(f"    public static int {name}(int x) => char.{op}((char)({value})) ? 1 : 0;")
        name = op + "_String"
        batches[name] = op, None
        methods.append(f'    public static int {name}(int x) => char.{op}("aZ7\\u0661", x & 3) ? 1 : 0;')
    for name in batches:
        calls.append(f"        Row(nameof({name}), {name});")
    code = "\n".join(["using System;", "public static class Entry", "{", *methods,
                      ORACLE, *calls, "    }", "}"])
    caller = build(out / "caller", "CharCategories", code, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    path, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(path)) == CORE, "reference CoreLib mismatch")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    rows, sites = {}, {}
    for name, record, site in zip(batches, proc.stdout.decode("ascii").splitlines(), metadata, strict=True):
        owner, member, *values = record.split("\t")
        require((owner, member) == ("Entry", name) and len(values) == 5 and set(values) <= {"0", "1"}, name)
        rows[name] = list(map(int, values))
        key, method, il, raw, token, target, sig = site.split("\t")
        op, units = batches[name]
        require(key == name and target == "System.Char::" + op, "method mismatch")
        require((sig == "00010203" and token == TARGETS[op][0]) if units else
                (sig == "0002020E08" and token == STRING[op]), "overload mismatch")
        sites[name] = method, il, raw, token, target
    return caller, rows, sites, batches


def category_events(entry, site, op, unit, client):
    """Expected CoreLib edges for one call, with caller-specific image and operands."""
    method, il, raw, root, target = site
    require((root, target) == (TARGETS[op][0], "System.Char::" + op), "wrong category root")
    frame = [entry, client, method, il, raw, CORE, root, target]
    result = [frame + ["enter"]]

    def call(source, offset, token, owner, operand=None, event="both"):
        row = [entry, CORE, source, f"IL_{offset:04X}", operand or token, CORE, token, owner]
        for action in ("enter", "return") if event == "both" else [event]:
            result.append(row + [action])

    common = whitespace_events(entry, method, il, raw, client, unit)
    # The same IsLatin1 subtree is called at IL_0001 in all four predicates.
    for row in common[1:7]:
        if row[2] == "06000E3A":
            row[2] = root
        result.append(row)
    if unit < 256:
        if op == "IsDigit":
            call(root, 0x0D, "06000E35", "System.Char::IsBetween")
        else:
            call(root, 8, "06000E17", "System.Char::get_Latin1CharInfo")
            getter = "System.ReadOnlySpan`1::get_Item"
            call(root, 0x11, "06001CD9", getter, "0A000275", "enter")
            call("06001CD9", 0x16, "06008364", "System.Runtime.CompilerServices.Unsafe::Add",
                 "2B0004B3", "service")
            call(root, 0x11, "06001CD9", getter, "0A000275", "return")
    else:
        category, data = "06003389", "0600338E"
        owner = "System.Globalization.CharUnicodeInfo::GetUnicodeCategory"
        offset = 0x14 if op == "IsDigit" else 0x1F
        call(root, offset, category, owner, event="enter")
        call(category, 1, data, owner + "NoBoundsChecks", event="enter")
        # The four table lookups in the two CoreLib methods have the same
        # call offsets, operands and descendants but different immediate callers.
        for row in common[8:-2]:
            if row[2] == "0600337F":
                row[2] = data
            result.append(row)
        call(category, 1, data, owner + "NoBoundsChecks", event="return")
        call(root, offset, category, owner, event="return")
    return result + [frame + ["return"]]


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
                method, il, raw, token, target = sites[name]
                entry = "Entry::" + name
                if route != "reject":
                    outcome = ([target, il, "20000", token, entry, method] if route == "managed" else
                               [entry, il, "1005E", f"{TARGETS[op][1]:08X}", entry, method])
                    expected.extend([[entry, il, "28", raw, entry, method], outcome] * len(INPUTS))
                if route == "managed":
                    if units:
                        for unit in units:
                            events.extend(category_events(entry, sites[name], op, unit, hashes[caller]))
                    else:
                        source = "aZ7\u0661"
                        single = method, il, raw, TARGETS[op][0], target
                        for x in INPUTS:
                            unit = ord(source[x & 3])
                            scalar = category_events(entry, single, op, unit, hashes[caller])
                            events.extend(indexed_events(entry, sites[name], op, unit, hashes[caller], scalar,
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
