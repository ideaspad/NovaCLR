"""Audit the nine signed and unsigned 32-bit and 64-bit range guards from .NET 10.0.14.

python -B tests/compat/bcl_audit/range_guards.py --hosts HOSTS --runtime FX --out NEW
Use --before for a pre-migration host pair. Add --before-ordered if it already executes
the seven signed non-equality guards in IL, or --before-signed if all nine signed guards
execute in IL. Use --recovery for string_search_recovery.exe.
"""

import argparse
from collections import Counter
from types import SimpleNamespace
from pathlib import Path
import subprocess

from string_char_edges import CORE_SHA, digest, invoke, patch, reject
from external_cases import build
from joint_pe import Image
from time_comparers import check_edge, check_initialization
from migration import require
from scalar_cases import framework


# Public and private MethodDefs, SR getter, nested MethodSpec, four caller sites and retired dispatch ID.
SITES = {
    "Negative": ("06000CB1", "06000CA8", "0600217A", "2B000214", (9, 13, 9, 14), 3),
    "NegativeOrZero": ("06000CB2", "06000CA9", "0600217B", "2B000215", (8, 12, 8, 13), 4),
    "Zero": ("06000CB0", "06000CA7", "06002179", "2B000213", (9, 13, 9, 14), 5),
    "LessThan": ("06000CB7", "06000CAC", "0600217E", "2B00021A", (17, 23, 10, 16), 10),
    "GreaterThan": ("06000CB5", "06000CAA", "0600217C", "2B000218", (16, 22, 9, 15), 8),
    "LessThanOrEqual": ("06000CB8", "06000CAD", "0600217F", "2B00021B", (17, 23, 10, 16), 11),
    "GreaterThanOrEqual": ("06000CB6", "06000CAB", "0600217D", "2B000219", (17, 23, 10, 16), 9),
    "Equal": ("06000CB3", "06000CAE", "06002181", "2B000216", (25, 34, 10, 28), 6),
    "NotEqual": ("06000CB4", "06000CAF", "06002180", "2B000217", (25, 34, 10, 28), 7),
}
ARGUMENTS = (0, 1, -1, -2147483648, 2147483647)
VALUES = {
    "Negative32": (1, 1, -1013046641, -642633843, 1),
    "NegativeOrZero32": (692706218, 1, 561778378, -9974294, 1),
    "Zero32": (-1552390764, 1, 1, 1, 1),
    "LessThan32": (532256740, 1, 166993522, 24979568, 1),
    "GreaterThan32": (1, 1, 1, 1, -1470558424),
    "LessThanOrEqual32": (-1103482936, 987251934, -1567725554, 1292168972, 1),
    "GreaterThanOrEqual32": (1, -1944090113, 1, 1, -1313012690),
    "Negative64": (1, 1, -921030393, 1525663253, 1),
    "NegativeOrZero64": (692706218, 1, -684400118, -1121227034, 1),
    "Zero64": (-1552390764, 1, 1, 1, 1),
    "LessThan64": (532256740, 1, 24927108, -1951750510, 1),
    "GreaterThan64": (1, -457667397, 1, 1, -1257114836),
    "LessThanOrEqual64": (-1103482936, 1, -1955016984, 1629192310, 1),
    "GreaterThanOrEqual64": (1, 985718375, 1, 1, -969301032),
    "Equal32": (1602136404, 1, 1, 240805462, 1),
    "NotEqual32": (1, -1148331297, 1934166095, 1, -2124890817),
    "Equal64": (1602136404, 1, 1, -136661812, 1),
    "NotEqual64": (1, -1026098731, -58700729, 1, -1028794265),
    "NegativeU32": (1, 1, 1, 1, 1),
    "NegativeOrZeroU32": (692706218, 1, 1, 1, 1),
    "ZeroU32": (-1552390764, 1, 1, 1, 1),
    "LessThanU32": (532256740, 1, 1, 1, 1),
    "GreaterThanU32": (1, 1, -2107804227, -97184835, -1747321665),
    "LessThanOrEqualU32": (-1103482936, 987251934, 1, 1, 1),
    "GreaterThanOrEqualU32": (1, -1944090113, 1420444845, -371316375, 1514896781),
    "NegativeU64": (1, 1, 1, 1, 1),
    "NegativeOrZeroU64": (692706218, 1, 1, 1, 1),
    "ZeroU64": (-1552390764, 1, 1, 1, 1),
    "LessThanU64": (532256740, 1, 1, 1, 1),
    "GreaterThanU64": (1, 1, 1019058445, 84055205, -457667397),
    "LessThanOrEqualU64": (-1103482936, 987251934, 1, 1, 1),
    "GreaterThanOrEqualU64": (1, -1944090113, 2145823725, -1034872943, 464923597),
    "EqualU32": (1, 1, 1320998753, 1, 1),
    "NotEqualU32": (-2007078874, -251205818, 1, -1844002302, 1436887316),
    "EqualU64": (1, 1, 652694025, 1, 1),
    "NotEqualU64": (1913956542, -359745554, 1, -2146885182, 265849147),
}
# CLI type tag, CompareTo, Equals, IsNegative and IsZero MethodDefs.
INTEGERS = {
    "32": (8, "0600165A", "0600165C", "060016BB", "060016C3"),
    "64": (10, "060016EC", "060016EE", "0600174D", "06001755"),
    "U32": (9, "060027E0", "060027E2", "06002841", "06002849"),
    "U64": (11, "06002871", "06002873", "060028D2", "060028DA"),
}
SUMMARY = "NovaCLR priority methods=36 rows=180 exceptions=0"
CATCH = "System.ArgumentOutOfRangeException"


def reference(out, source):
    out.mkdir(parents=True)
    dll = build(out / "caller", "RangeGuards", source.read_text(encoding="utf8"),
                "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                         cwd=out, capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "metadata.txt").write_bytes(run.stderr)
    oracle = ["\t".join(["Entry", name, *map(str, values)]) for name, values in VALUES.items()]
    require(run.stdout.decode("ascii").splitlines() == oracle, "reference outcomes changed")
    return dll


def integer(name):
    return name[-3:] if name.endswith(("U32", "U64")) else name[-2:]


def retired_path(name, before):
    return before == "legacy" or (before == "ordered" and name.startswith(("Equal", "NotEqual")))


def refused(name, before):
    kind = integer(name)
    return (retired_path(name, before) and kind != "32") or (
        before in ("ordered", "signed") and kind.startswith("U"))


def site(name):
    index = list(VALUES).index(name)
    kind = integer(name)
    il = SITES[name.removesuffix(kind)][4][list(INTEGERS).index(kind)]
    return f"06{5 + index:06X}", f"IL_{il:04X}", f"2B{1 + index:06X}"


def expected(app, core, before):
    calls, events = [], []
    for name, values in VALUES.items():
        kind = integer(name)
        guard = name.removesuffix(kind)
        tag, ordering, element, negative, zero = INTEGERS[kind]
        public, helper, getter, nested, _, retired = SITES[guard]
        entry, method = "Entry::" + name, core.method(public)
        owner, label, token = site(name)
        equality = guard in ("Equal", "NotEqual")
        binary = equality or "Than" in guard
        signature = "100103011e001e000e" if binary else "100102011e000e"
        require(app.method(owner).full_name == entry and method.owner == CATCH and
                method.name == "ThrowIf" + guard and method.flags == 0x96 and
                core.method(helper).owner == CATCH and core.method(helper).flags == 0x91 and
                method.signature.hex() == core.method(helper).signature.hex() == signature and
                app.site(owner, label, token)[1] == (method.name, signature, f"0a01{tag:02x}"), entry)
        if refused(name, before):
            continue

        def frame(parent, il, target, action, raw=None):
            source = app if parent == owner else core
            raw = raw or target
            if action == "throw":
                require(parent == target and core.method(target).code[il] == 0x7a, target)
                raw = "00000000"
            else:
                source.site(parent, f"IL_{il:04X}", raw)
            if action == "enter":
                require(core.method(target).ordinary_il(), target + " requires IL")
            events.append([entry, source.sha, parent, f"IL_{il:04X}", raw, CORE_SHA, target,
                           core.method(target).full_name, action])

        for arg, value in zip(ARGUMENTS, values, strict=True):
            calls.append([entry, label, "28", token, entry, owner])
            if retired_path(name, before):
                calls.append([entry, label, "10075", f"{retired:08X}", entry, owner])
                continue
            throws = value != 1
            calls.append([method.full_name, label, "20001" if throws else "20000", public, entry, owner])
            frame(owner, int(label[3:], 16), public, "enter", token)
            predicates = []
            if equality:
                frame(public, 0, "0600A2BE", "enter", "0A000076")
                frame(public, 0, "0600A2BE", "return", "0A000076")
                frame(public, 7, "0600A2CD", "enter", "0A00024C")
                frame("0600A2CD", 19, element, "enter", "0A001B80")
                frame("0600A2CD", 19, element, "return", "0A001B80")
                frame(public, 7, "0600A2CD", "return", "0A00024C")
            elif binary:
                predicates.append((3, ordering, "0A00013C"))
            elif guard != "Zero":
                predicates.append((1, negative, "0A00024B"))
            if guard == "Zero" or (guard == "NegativeOrZero" and (arg >= 0 or kind.startswith("U"))):
                predicates.append((1 if guard == "Zero" else 15, zero, "0A00024A"))
            for il, target, operand in predicates:
                frame(public, il, target, "enter", operand)
                frame(public, il, target, "return", operand)
            if throws:
                private_site = 17 if equality else 20 if binary else 30 if guard == "NegativeOrZero" else 16
                frame(public, private_site, helper, "enter", nested)
                frame(helper, 7, getter, "enter")
                frame(getter, 5, "06001F56", "service")
                frame(helper, 7, getter, "return")
                formatting = 43 if equality else 25 if binary else 19
                frame(helper, formatting, "06001F59" if binary else "06001F58", "service")
                frame(helper, formatting + 5, "06000CA2", "service")
                frame(helper, formatting + 10, helper, "throw")
                frame(public, private_site, helper, "unwind", nested)
            frame(owner, int(label[3:], 16), public, "unwind" if throws else "return", token)
    return calls, events


def check_defaults(events, library, expected_kinds=None):
    """Check each closed static initializer and keep the getter enter and return in the guard trace."""
    guard, stack, initialized = [], [], set()
    calls, services = [], Counter()
    for row in events:
        entry, _, caller, _, _, _, target, _, event = row
        if target == "0600A2BE":
            guard.append(row)
            if event == "enter":
                require(not stack, "re-entrant guard equality getter")
                stack.append(row[:-1])
            else:
                require(event == "return" and stack == [row[:-1]], "wrong equality getter return")
                stack.pop()
                kind = integer(entry)
                if kind not in initialized:
                    check_initialization(calls, services, True)
                    initialized.add(kind)
                else:
                    require(not calls and not services, "repeated equality initialization")
                calls, services = [], Counter()
        elif stack:
            require(entry == stack[0][0] and (event == "return" or caller == stack[-1][6]),
                    "wrong initialization caller")
            if event == "return":
                require(len(stack) > 1 and row[:-1] == stack.pop(), "wrong initialization return")
                continue
            require(event in ("enter", "service"), "unexpected initializer unwind")
            check_edge(library, SimpleNamespace(row=row[:-1], event=event))
            rid = int(target[2:], 16)
            if event == "service":
                services[rid] += 1
            else:
                calls.append(rid)
                stack.append(row[:-1])
        else:
            guard.append(row)
    require(not stack and initialized == (set(INTEGERS) if expected_kinds is None else expected_kinds),
            "missing closed equality initializer")
    return guard


def reason(name, before=None):
    if before in ("ordered", "signed") and not retired_path(name, before) and integer(name).startswith("U"):
        return "invalid range guard specialization"
    return "unsupported MethodSpec substitution" if integer(name) != "32" else "unsupported external MethodSpec"


def compare(hosts, out, dll, inputs, label, trace=None, before=False):
    code, stdout, stderr, paths = invoke(hosts, out, dll, inputs, label, out / "oracle.tsv")
    passed, failures = [], []
    for name, values in VALUES.items():
        if trace is not None and not refused(name, before):
            passed.append(f"PASS Entry::{name} 5")
            continue
        owner, il, _ = site(name)
        for arg, value in zip(ARGUMENTS, values, strict=True):
            failures.append(f"Entry::{name} input={arg} expected={value} actual=-2147483648 status=5")
            failures.append(f"  invoke: 0x{owner} {il}: {reason(name, before)} [{dll.name}!Entry.{name}]")
    require(code == int(bool(failures)) and stdout.decode("ascii").splitlines() == passed + [SUMMARY] and
            stderr.decode("ascii").splitlines() == failures, label + " wrong results or refusals")
    if trace is None:
        require(all(path.stat().st_size == 0 for path in paths), label + " executed before rejection")
        print(label, "180 pre-execution refusals per host", flush=True)
        return
    dispatch, events = ([row.split("\t") for row in path.read_text(encoding="utf8").splitlines()] for path in paths)
    # Skip the observer's ParamName, ActualValue, Message and UTF-16 hashing calls.
    direct = [row for row in dispatch if row[2] == "10075" or row[3].startswith("2B") or
              row[0].startswith(CATCH + "::ThrowIf")]
    observers = {"06000002", "06000003", "06000004", "06000029", "0600002A", "0600098A", "060009E1"}
    inner = [row for row in events if row[2] not in observers]
    if not before or before == "signed":
        library = Image(next(image for image in inputs if image.name == "System.Private.CoreLib.dll"), CORE_SHA)
        try:
            inner = check_defaults(inner, library, {"32", "64"} if before == "signed" else None)
        finally:
            library.close()
    require((direct, inner) == trace, label + " range guard dispatch or nested IL changed")
    print(label, len(passed) * 5, "values,", len(direct), "dispatches,", len(inner), "guard events", flush=True)


def recovery(out, driver, dll, facade, core):
    for name in ("Negative32", "LessThanOrEqual64", "Equal32", "NotEqual64",
                 "NegativeOrZeroU32", "GreaterThanU64", "EqualU32", "NotEqualU64"):
        owner, il, _ = site(name)
        run = subprocess.run([driver, dll, facade, core, dll.name, name, owner, il,
                              *map(str, VALUES[name]), reason(name)], cwd=out, capture_output=True, timeout=180)
        (out / f"recovery.{name}.log").write_bytes(run.stdout + run.stderr)
        require(run.returncode == 0 and not run.stderr and
                run.stdout.splitlines()[-1:] == [b"PASS accepted=12 rejected=36 stale=1"], name + " recovery")
    print("same handles recovered in both registration orders", flush=True)


def validate(hosts, out, dll, facade, core, before, driver, before_mode="legacy"):
    app = Image(dll, digest(dll))
    library = Image(core, CORE_SHA)
    try:
        trace = expected(app, library, False)
        if before:
            compare(before, out, dll, [facade, core], "before", expected(app, library, before_mode), before_mode)
        bodies = {key: library.method(key).code.hex() for key in
                  ("06000CB1", "06000CB2", "06000CB8", "06000CAD", "06000CB3", "06000CB4", "06000CAE", "0600A2CD")}
    finally:
        library.close()
        app.close()
    compare(hosts, out, dll, [facade, core], "linked", trace)
    compare(hosts, out, dll, [core, facade], "reverse", trace)
    compare(hosts, out, dll, [], "absent")
    compare(hosts, out, dll, [core], "no-facade")
    recovery(out, driver, dll, facade, core)
    reject(hosts, out, dll, [facade], "no-core", "Negative64", 5, "0x0600000C IL_000D: assembly: missing identity")
    reject(hosts, out, dll, [facade, core, core], "duplicate", "LessThan32", 5,
           "0x06000008 IL_0011: assembly: ambiguous identity")
    for label, pattern, offset, value, name, status, location in (
        ("short", "030A0108", 3, 6, "Negative32", 5, "0x06000005 IL_0009"),
        ("ushort", "030A010A", 3, 7, "LessThan64", 5, "0x0600000F IL_0017"),
        ("wrong-u32", "030A0109", 3, 0x0C, "NegativeU32", 5, "0x06000017 IL_0009"),
        ("wrong-u64", "030A010B", 3, 0x0D, "LessThanU64", 5, "0x06000021 IL_0010"),
        ("owner", "07100102011E000E", 5, 0x13, "Zero32", 3, "0x06000007 IL_0009"),
        ("key", "08B03F5F7F11D50A3A", 8, 0x3B, "Zero32", 5, "0x06000007 IL_0010"),
    ):
        bad = patch(out, label, dll, pattern, offset, value)
        reject(hosts, out, bad, [facade, core], label, name, status, location)
    for label, body, offset, value, name in (
        ("predicate", "06000CB1", 8, 0x4A, "Negative32"),
        ("second-predicate", "06000CB2", 22, 0x4B, "NegativeOrZero64"),
        ("private", "06000CB1", 17, 0x13, "Negative64"),
        ("comparison", "06000CB8", 21, 0x1A, "LessThanOrEqual32"),
        ("resource", "06000CAD", 8, 0x7E, "LessThanOrEqual64"),
        ("getter", "06000CB3", 1, 0x75, "Equal32"),
        ("equals", "06000CB4", 8, 0x4D, "NotEqual64"),
        ("equal-private", "06000CB3", 18, 0x17, "Equal64"),
        ("equal-resource", "06000CAE", 8, 0x80, "Equal32"),
        ("constrained", "0600A2CD", 26, 0x81, "NotEqual32"),
        ("unsigned-predicate", "06000CB2", 22, 0x4B, "NegativeOrZeroU64"),
        ("unsigned-private", "06000CB8", 21, 0x1A, "LessThanOrEqualU32"),
        ("unsigned-equality", "0600A2CD", 26, 0x81, "NotEqualU64"),
    ):
        bad = patch(out, label, core, bodies[body], offset, value)
        owner, il, _ = site(name)
        reject(hosts, out, dll, [facade, bad], label, name, 5, f"0x{owner} {il}")
    compare(hosts, out, dll, [facade, core], "restored", trace)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("RangeGuards.cs.in"))
    parser.add_argument("--before", type=Path)
    parser.add_argument("--before-ordered", action="store_true")
    parser.add_argument("--before-signed", action="store_true")
    parser.add_argument("--recovery", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    hosts = args.hosts.resolve()
    facade, core = framework(args.runtime.resolve())
    dll = reference(out, args.source.resolve())
    mode = "signed" if args.before_signed else "ordered" if args.before_ordered else "legacy"
    validate(hosts, out, dll, facade, core, args.before.resolve() if args.before else None,
             args.recovery.resolve() if args.recovery else hosts / "string_search_recovery.exe", mode)


if __name__ == "__main__":
    main()
