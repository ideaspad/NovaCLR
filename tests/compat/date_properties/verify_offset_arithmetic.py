"""Check original .NET 10.0.14 DateTimeOffset arithmetic and failure paths.

python -B tests/compat/date_properties/verify_offset_arithmetic.py --hosts HOSTS --out NEW [--baseline OLD]
Both priority hosts, SDK and framework match verify.py. OLD precedes the five arithmetic roots.
"""
import argparse
from collections import Counter
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors


OFFSET = "System.DateTimeOffset::"
DATE = "System.DateTime::"
SPAN = "System.TimeSpan::"
ROOTS = {
    "06001183": ("Add", "060010CE"),
    "060011A6": ("Subtract", "06001115"),
    "060011BF": ("op_Addition", "0600112E"),
    "060011C0": ("op_Subtraction", "0600112F"),
    "0600118B": ("AddTicks", "060010D8"),
}
PUBLIC = {OFFSET + name for name, _ in ROOTS.values()}


def graph(token, failure):
    # Edges are relative to each pinned caller definition. Use the actual
    # signature-specific tokens for the private and public Add overloads.
    operation, arithmetic = ROOTS[token]
    operator = operation.startswith("op_")
    clock = "06001171"
    date = "060010AE"
    helper = "0600118D"
    validate = "060011BC"
    yield token, 4 if operator else 2, clock, OFFSET + "get_ClockDateTime"
    yield clock, 1, "06001180", OFFSET + "get_UtcTicks"
    yield clock, 21, date, DATE + "CreateUnchecked"
    yield date, 1, "060010AD", DATE + ".ctor"
    yield token, 10 if operator else 11, arithmetic, DATE + operation
    if operation == "Add":
        yield arithmetic, 7, "060010D8", DATE + "AddTicks"
        arithmetic = "060010D8"
    yield arithmetic, 2 if operator else 1, "06001105", DATE + "get_Ticks"
    if failure == "local":
        position = 27 if operator else 26 if operation == "Subtract" else 21
        yield arithmetic, position, "060010B7", DATE + "ThrowDateArithmetic"
        return
    position = 34 if operator else 32 if operation == "Subtract" else 27
    yield arithmetic, position, "060010CD", DATE + "get_InternalKind"
    yield arithmetic, position + 6, "060010AD", DATE + ".ctor"
    yield token, 15 if operator else 16, helper, OFFSET + "Add"
    yield helper, 8, "0600117C", OFFSET + "get_Offset"
    yield "0600117C", 14, "0600251A", SPAN + ".ctor"
    yield helper, 13, validate, OFFSET + "ValidateDate"
    yield validate, 2, "06001105", DATE + "get_Ticks"
    yield validate, 9, "0600251F", SPAN + "get_Ticks"
    if failure == "utc":
        yield validate, 27, "060011D0", OFFSET + "<ValidateDate>g__ThrowOutOfRange|128_0"
        return
    yield validate, 32, date, DATE + "CreateUnchecked"
    yield date, 1, "060010AD", DATE + ".ctor"
    yield helper, 18, "0600115F", OFFSET + ".ctor"

def sequence(edge, failure):
    # Generate a complete expected call tree. An exception unwinds only the
    # still-open calls, after its resource and exception construction services.
    entry, _, _, _, _, _, token, _ = edge
    stack = [edge]
    yield (*edge, "enter")
    for parent, pos, child, target in graph(token, failure):
        while stack and stack[-1][6] != parent:
            yield (*stack.pop(), "return")
        require(stack, "inconsistent expected call tree")
        stack.append((entry, CORE, parent, f"IL_{pos:04X}", child, CORE, child, target))
        yield (*stack[-1], "enter")
    if failure:
        _, _, _, _, _, _, helper, target = stack[-1]
        if failure == "utc":
            pos, resource, label = 5, "06002124", "System.SR::get_Argument_UTCOutOfRange"
        else:
            pos, resource, label = 32, "0600213F", "System.SR::get_ArgumentOutOfRange_DateArithmetic"
        getter = entry, CORE, helper, f"IL_{pos:04X}", resource, CORE, resource, label
        yield (*getter, "enter")
        yield (entry, CORE, resource, "IL_0005", "06001F56", CORE, "06001F56",
               "System.SR::GetResourceString", "service")
        yield (*getter, "return")
        yield (entry, CORE, helper, f"IL_{pos+5:04X}", "06000CA0", CORE, "06000CA0",
               "System.ArgumentOutOfRangeException::.ctor", "service")
        yield (entry, CORE, helper, f"IL_{pos+10:04X}", "00000000", CORE, helper, target, "throw")
    while stack:
        yield (*stack.pop(), "unwind" if failure else "return")


def argument_checks(raw, caller):
    # The fixture compares ParamName with "offset", "value" and "t" in that
    # order. NY11 links String equality. Verify these observation calls
    # separately so they never inflate the date arithmetic totals.
    for i, row in enumerate(raw):
        if row[0] != "System.String::op_Equality":
            continue
        _, il, status, token, entry, method = row
        source = raw[i-1]
        require(i and status == "20000" and token == "06000989" and
                source[:3] == [entry, il, "28"] and source[4:] == [entry, method] and
                source[3].startswith("0A"), "invalid argument-name comparison dispatch")
        yield entry, caller, method, il, source[3], CORE, token, row[0]


def comparisons(stream, edge, match):
    first = None
    for index in range(match):
        root = next(stream, None)
        require(root and root[:3] == edge[:3], "missing comparison in exception handler")
        site = int(root[3][3:], 16)
        require(site > int(edge[3][3:], 16) and (first is None or first < site),
                "wrong argument-name comparison order")
        first = site
        yield (*root, "enter")
        call = root[0], CORE, "06000989", "IL_0002", "06000987", CORE, "06000987", "System.String::Equals"
        yield (*call, "enter")
        if index + 1 != match:
            # Nonmatching names have different lengths. Equal literals share identity.
            for il in ("IL_000D", "IL_0013"):
                read = root[0], CORE, "06000987", il, "060009E2", CORE, "060009E2", "System.String::get_Length"
                yield (*read, "enter")
                yield (*read, "return")
        yield (*call, "return")
        yield (*root, "return")


def audit(dll, sites, captured, legacy=False):
    (raw, events), setup = separate_constructors(dll, captured)
    caller = digest(dll)
    direct, expected, reads = {}, [], Counter()
    checks, observations = argument_checks(raw, caller), Counter()
    require({s[4] for s in sites} == ROOTS.keys(), "wrong offset methods")
    for name, method, il, operand, token, target, _ in sites:
        entry = dll.stem + "::" + name
        require(target == OFFSET + ROOTS[token][0], "wrong offset overload")
        fault = name.endswith("Error")
        direct[entry, method, il, operand] = token, target, fault
        if not legacy:
            edge = entry, caller, method, il, operand, CORE, token, target
            for failure in (["local", "local", "utc", "utc", "local"] if fault else [None] * 5):
                expected.extend(sequence(edge, failure))
                if failure:
                    match = 1 if failure == "utc" else 3 if ROOTS[token][0].startswith("op_") else 2
                    for event in comparisons(checks, edge, match):
                        expected.append(event)
                        observations[event[-1]] += 1
        if fault or "Utc" in name:
            reads[entry, "06001180", OFFSET + "get_UtcTicks"] = 10 if fault else 5
        elif name.endswith("Offset"):
            reads[entry, "0600117D", OFFSET + "get_TotalOffsetMinutes"] = 5
        else:
            reads[entry, "0600117F", OFFSET + "get_Ticks"] = 5
    prepared = {"0600251A": 225} if legacy else {"0600251A": 255, "06001160": 135}
    require(Counter(group[0][6] for group in setup) == prepared, "wrong preparation constructors")

    observed = Counter()
    for i, (_, il, op, operand, entry, method) in enumerate(raw):
        key = entry, method, il, operand
        if key not in direct:
            continue
        token, target, fault = direct[key]
        require(op == "28" and i + 1 < len(raw), "wrong arithmetic call")
        after = raw[i + 1]
        require(after[1] == il and after[4:] == [entry, method], "wrong arithmetic dispatch site")
        if legacy:
            require(after[2] == "100D9", "wrong prior offset binding")
        else:
            require(after[0] == target and after[2:4] == ["20001" if fault else "20000", token],
                    "missing arithmetic dispatch")
        observed[key] += 1
    require(len(direct) == (25 if legacy else 30) and observed == {key: 5 for key in direct},
            "missing direct arithmetic site")

    # Separate the observation calls from the operation under test. This
    # keeps reads of the original value after a catch out of the failed tree.
    actual, stack, seen = [], [], Counter()
    for row in events:
        require(len(row) == 9 and row[5] == CORE, "bad managed event")
        if not stack and row[1] == caller and row[6] in ("0600117F", "06001180", "0600117D"):
            seen[row[0], row[6], row[7]] += 1
        elif not stack:
            actual.append(tuple(row))
            continue
        if row[-1] == "enter":
            if stack:
                require(row[0] == stack[-1][0] and row[1] == CORE and row[2] == stack[-1][6],
                        "wrong observer caller")
            stack.append(row[:-1])
        else:
            require(row[-1] == "return" and stack and stack.pop() == row[:-1], "unbalanced observer")
    require(not stack and seen == reads, "missing result or preservation check")
    require(len(actual) == len(expected), f"arithmetic events {len(actual)} expected {len(expected)}")
    for index, (row, desired) in enumerate(zip(actual, expected)):
        require(row == desired, f"arithmetic event {index} got {row} expected {desired}")
    require(next(checks, None) is None and
            observations == ({} if legacy else {"enter": 134, "return": 134}), "wrong name checks")
    return Counter(row[-1] for row in actual) - observations


def reject_changes(hosts, dll, cases, sites, facade, core):
    # Mutate disposable copies for NovaCLR only. The oracle used unmodified assemblies.
    source = next(bytes.fromhex(row[6]) for row in sites if row[0] == "PlusWallLow")
    require(len(source) == 8 and source[:3] == bytes.fromhex("000211") and
            source[3:5] == source[5:7] and source[3] != source[7], "wrong operator signature")
    pattern = bytes([len(source)]) + source
    image = dll.read_bytes()
    require(image.count(pattern) == 1, "ambiguous operator")
    bad = dll.parent / "invalid-operator.dll"
    try:
        for label, slot in (("return", 4), ("left", 6), ("right", 8)):
            changed = bytearray(pattern)
            changed[slot] = pattern[4] if slot == 8 else pattern[8]
            bad.write_bytes(image.replace(pattern, changed))
            run(hosts, bad, label, [cases["PlusWallLow"]], [facade, core], reject=5)
    finally:
        bad.unlink(missing_ok=True)

    constructor = "02047D0204000402037D030400042A"
    helper = "027B030400040302287C11000628BC110006735F1100062A"
    operator = "0F000F00287111000603282E110006288D1100062A"
    check = "0F0028051100060F01281F250006592521FF3F37F47528CA2B360528D011000628AE1000062A"
    changes = (
        ("no-date", constructor, "02047D02040004", "00" * 7, 3),
        ("no-offset", constructor, "02037D03040004", "00" * 7, 3),
        ("repeat-date", constructor, "02037D03040004", "02047D02040004", 3),
        ("field", constructor, "7D02040004", "7DF5030004", 5),
        ("store-type", constructor, "047D02040004", "037D02040004", 3),
        ("constructor", helper, "735F110006", "73AD100006", 5),
        ("duration", operator, "03282E110006", "02282E110006", 3),
        ("validate", check, "0F01281F250006", "0F00281F250006", 3),
    )
    image = core.read_bytes()
    clone = dll.parent / "changed.dll"
    try:
        for label, pattern, source, target, status in changes:
            body, before, after = map(bytes.fromhex, (pattern, source, target))
            require(image.count(body) == body.count(before) == 1 and len(before) == len(after),
                    "ambiguous " + label)
            clone.write_bytes(image.replace(body, body.replace(before, after)))
            run(hosts, dll, label, [cases["PlusWallLow"]], [facade, clone], reject=status)
    finally:
        clone.unlink(missing_ok=True)


def verify(opts):
    hosts, out = opts.hosts.resolve(), opts.out.resolve()
    dotnet = opts.dotnet.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(p) for p in deps] == [FACADE, CORE], "wrong original implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="OffsetArithmetic", methods=30,
                                 site_count=30, public=PUBLIC, sweep=False)
    for prefix in ("Add", "Subtract", "Plus", "Minus", "AddTicks"):
        local = "2" if prefix in ("Plus", "Minus") else "1"
        require(cases[prefix + "Error"].split("\t")[2:] == [local, local, "3", "3", local],
                "unexpected overflow or original argument name")
        require(cases[prefix + "Offset"].split("\t")[2:] == ["0", "0", "840", "-840", "-330"],
                "wrong offset preserved")
    if opts.baseline:
        positive = [s for s in sites if not s[0].endswith("Error")]
        old = run(opts.baseline.resolve(), dll, "before", [cases[s[0]] for s in positive], deps)
        audit(dll, positive, old, legacy=True)
        print("PASS 125 prior offset bindings on in-range inputs")
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    current = run(hosts, dll, "audit", cases.values(), deps)
    actions = audit(dll, sites, current)
    require(actions == {"enter": 2585, "return": 2497, "unwind": 88, "service": 50, "throw": 25},
            "wrong arithmetic totals")
    print("PASS 5 original methods, 150 calls, 125 results, 15 local and 10 UTC exceptions")
    subset = [cases[k] for k in ("AddOffset", "SubtractUtcLow", "PlusWallHigh", "MinusError", "AddTicksError")]
    run(hosts, dll, "missing", subset, deps[:1], reject=5)
    run(hosts, dll, "duplicate", subset, [*deps, deps[1]], reject=5)
    reject_changes(hosts, dll, cases, sites, *deps)
    require([digest(p) for p in deps] == [FACADE, CORE], "changed original implementation")
    recovery = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    require(recovery == current, "changed trace after rejection")
    print("PASS 105 pre-dispatch rejections and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
