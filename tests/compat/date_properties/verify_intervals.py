"""Original DateTimeOffset differences and comparisons in the .NET 10.0.14 implementation.

python -B tests/compat/date_properties/verify_intervals.py --hosts HOSTS --out NEW [--baseline OLD]
Use the x64 SDK and both priority hosts pinned by verify.py. OLD is the host before this change.
"""
import argparse
from collections import Counter
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors


OFFSET = "System.DateTimeOffset::"
PUBLIC = {OFFSET + name for name in (
    "Subtract op_Subtraction Compare CompareTo Equals EqualsExact GetHashCode "
    "op_Equality op_Inequality op_LessThan op_GreaterThan op_LessThanOrEqual op_GreaterThanOrEqual"
).split()}
CONSTRAINED = {"06001191", "0600119B"}


def children(name, token):
    # Relative to the selected MethodDef. All calls in these bodies are
    # direct CoreLib definitions, including the Int64 helpers on local copies.
    ticks = ("06001180", OFFSET + "get_UtcTicks")
    if name in ("Null", "Other"):
        return []
    if token == "0600119B":
        return [(1, *ticks), (9, "060016EF", "System.Int64::GetHashCode")]
    if token == "06001191":
        return [(9, *ticks), (23, *ticks)]
    if token in ("0600118E", "06001190"):
        first = 2 if token == "0600118E" else 1
        return [(first, *ticks), (first + 10, *ticks), (first + 15, "060016EC", "System.Int64::CompareTo")]
    first = 1 if token in ("06001192", "06001193", "060011A5") else 2
    nested = [(first, *ticks), (first + 7, *ticks)]
    if token in ("060011A5", "060011C1"):
        nested.append((first + 13, "0600251A", "System.TimeSpan::.ctor"))
    return nested


def audit(dll, sites, captured, legacy=False):
    (raw, events), setup = separate_constructors(dll, captured)
    prepared = {"0600251A": 70, "060010AC": 5}
    if not legacy:
        prepared["06001160"] = 70
    require(Counter(group[0][6] for group in setup) == prepared,
            "unexpected operand construction")
    require(len({site[4] for site in sites}) == 15, "wrong offset definition count")
    calls, roots, expected, direct = Counter(), Counter(), Counter(), {}
    caller = digest(dll)
    for name, method, il, operand, token, target, _ in sites:
        entry = dll.stem + "::" + name
        constrained = token in CONSTRAINED
        # The source contains callvirt. Its verified instruction begins
        # six bytes earlier at the constrained prefix.
        offset = f"IL_{int(il[3:], 16) - 6:04X}" if constrained else il
        key = entry, method, il, operand
        direct[key] = ("6F" if constrained else "28", offset, token, target)
        calls[key] += 5
        if not legacy:
            roots[entry, caller, method, offset, operand, CORE, token, target] += 5
            for pos, child, label in children(name, token):
                expected[entry, CORE, token, f"IL_{pos:04X}", child, CORE, child, label] += 5

    observed = Counter()
    for i, (_, il, op, operand, entry, method) in enumerate(raw):
        key = entry, method, il, operand
        if key not in direct:
            continue
        opcode, offset, token, target = direct[key]
        require(op == opcode and i + 1 < len(raw), "wrong interval call")
        after = raw[i + 1]
        require(after[1] == offset and after[4:] == [entry, method], "wrong dispatch source")
        if legacy:
            require(after[2] == "100D9", "baseline is not an offset binding")
        else:
            require(after[0] == target and after[2:4] == ["20000", token], "missing original dispatch")
        observed[key] += 1
    require(observed == calls and calls.total() == 95, "wrong public dispatch count")

    stack, actual, observed, reads = [], Counter(), Counter(), Counter()
    for row in events:
        require(len(row) == 9 and row[5] == CORE, "invalid interval event")
        edge = tuple(row[:-1])
        if row[-1] == "enter":
            if stack:
                require(row[0] == stack[-1][0] and row[2] == stack[-1][6], "wrong nested caller")
                actual[edge] += 1
            elif row[6:8] == ["0600251F", "System.TimeSpan::get_Ticks"]:
                require(row[1] == caller, "wrong clock observer")
                reads[row[0].split("::")[-1]] += 1
            else:
                observed[edge] += 1
            stack.append(edge)
        else:
            require(row[-1] == "return" and stack and stack.pop() == edge, "unbalanced interval call")
    require(not stack and observed == roots and actual == expected, "missing or unexpected managed method")
    require(reads == {name: 5 for name in ("SubtractLow", "SubtractHigh", "MinusLow", "MinusHigh")},
            "missing interval read")
    require(len(events) == (40 if legacy else 630), "unexpected managed call count")


def reject_changes(hosts, dll, cases, sites, facade, core):
    # The reference runs on the unmodified images. Keep each control local to NovaCLR.
    source = next(bytes.fromhex(row[6]) for row in sites if row[0] == "SubtractLow")
    require(source[:3] == bytes.fromhex("200111") and len(source) == 6 and source[3] != source[5],
            "wrong interval signature")
    pattern = bytes([len(source)]) + source
    image = dll.read_bytes()
    require(image.count(pattern) == 1, "ambiguous caller")
    bad = dll.parent / "wrong-difference.dll"
    try:
        for label, target in (("wrong-return", pattern[:-3] + pattern[-1:] + pattern[-2:]),
                              ("wrong-argument", pattern[:-1] + pattern[-3:-2])):
            bad.write_bytes(image.replace(pattern, target))
            run(hosts, bad, label, [cases["SubtractLow"]], [facade, core], reject=5)
    finally:
        bad.unlink(missing_ok=True)

    changes = (
        ("field", "Exact", "0228801100060F012880110006330F027B03040004037B03040004FE012A",
         "037B03040004", "037B02040004", 5),
        ("box", "Boxed", "03751A0100022C1702288011000603A51A0100020A12002880110006FE012A162A",
         "A51A010002", "A517010002", 5),
        ("local", "Compare", "0F0028801100060A12000F01288011000628EC1600062A", "1200", "0F00", 3),
        ("receiver", "CompareTo", "0228801100060A12000F01288011000628EC1600062A", "1200", "0F01", 3),
        ("hash", "Hash", "0228801100060A120028EF1600062A", "1200", "0600", 3),
        ("constructor", "MinusLow", "0F0028801100060F01288011000659731A2500062A", "731A250006", "73AD100006", 5),
    )
    image = core.read_bytes()
    clone = dll.parent / "changed.dll"
    try:
        for label, name, pattern, source, target, status in changes:
            body, before, after = map(bytes.fromhex, (pattern, source, target))
            require(image.count(body) == body.count(before) == 1 and len(before) == len(after),
                    "ambiguous " + label)
            clone.write_bytes(image.replace(body, body.replace(before, after)))
            run(hosts, dll, label, [cases[name]], [facade, clone], reject=status)
    finally:
        clone.unlink(missing_ok=True)


def verify(opts):
    hosts, out = opts.hosts.resolve(), opts.out.resolve()
    dotnet = opts.dotnet.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(p) for p in deps] == [FACADE, CORE], "wrong original implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="OffsetIntervals", methods=19,
                                 site_count=19, public=PUBLIC, sweep=False)
    require(cases["Compare"].split("\t")[2:] == ["0", "1", "-1", "0", "-1"] and
            cases["Exact"].split("\t")[2:] == ["1", "0", "0", "0", "0"], "wrong boundary cases")
    if opts.baseline:
        old = run(opts.baseline.resolve(), dll, "before", cases.values(), deps)
        audit(dll, sites, old, legacy=True)
        print("PASS 95 prior offset bindings and 20 interval reads")
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    current = run(hosts, dll, "audit", cases.values(), deps)
    audit(dll, sites, current)
    print("PASS 15 original methods, 95 inputs, 95 direct entries, 315 entries and returns")
    subset = [cases[k] for k in ("Compare", "SubtractHigh", "MinusLow", "Boxed", "Hash", "Exact")]
    run(hosts, dll, "missing", subset, deps[:1], reject=5)
    run(hosts, dll, "duplicate", subset, [*deps, deps[1]], reject=5)
    reject_changes(hosts, dll, cases, sites, *deps)
    require([digest(p) for p in deps] == [FACADE, CORE], "changed original implementation")
    recovery = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    require(recovery == current, "changed trace after rejection")
    print("PASS 100 pre-dispatch rejections and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
