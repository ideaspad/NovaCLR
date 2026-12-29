"""Join Priority dispatches to exact interpolated-handler and Span call signatures."""
from collections import defaultdict
from dataclasses import dataclass
from itertools import zip_longest

from priority_joint import INVENTORY, check
from joint_report import records, write_table
from joint_stream import NATIVE, OUTCOME, actual_visit, fields
from priority import TRACE, binding


END, CLEAR, TEXT = "060082B8", "060082B9", "060082BA"
ROOTS = {END: 35, CLEAR: 5, TEXT: 5, "060009B1": 5, "060009B2": 5}
OBJECT, OVERRIDE = "060006EF", "060082B7"
SLICE, CONVERT = "06001E8C", "06001E89"
SERVICES = {"060009AE": 45, "06008364": 50}
PRIMITIVES = ("Boolean", "Char", "SByte", "Byte", "Int16", "UInt16", "Int32",
              "UInt32", "Int64", "UInt64", "Single", "Double", "String")
CONVERSIONS = {
    "Byte": ("10087", "00010000", 567), "Char": ("10094", "00000003", 125),
    "Int32": ("1003B", "00000000", 410), "Single": ("10114", "00000001", 15),
}
OBSERVER = {"100DC": ("00000019", "0000001A"), "100BA": ("00000044", "00000052")}
SITE = ("caller", "site", "opcode", "operand", "entry", "caller_method")
CALLS = (*SITE, "dispatch_site", "slot", "method", "instantiation", "binding",
         "ny3_route", "ny3_id", "ny4_route", "ny4_id", "audit_rows")


@dataclass(frozen=True)
class Target:
    slot: str
    method: str
    name: str
    instantiation: str
    stamp: str
    handler: str


def variants(row):
    """Closed generic arguments and the handler sub-ID are independent evidence."""
    token = row["tokens"]
    if token == OBJECT:
        yield "", "00000005"
    elif token in (SLICE, CONVERT):
        for arg in (*CONVERSIONS, "valuetype [System.Runtime]System.Range"):
            yield f"valuetype [System.Runtime]System.Span`1<{arg}>", ""
    elif token in SERVICES:
        yield "method<Int32>" if token == "06008364" else "", ""
    elif "arity=1" in row["signature"]:
        for code, arg in enumerate(PRIMITIVES, 2):
            yield f"method<{arg}>", f"{0x20 + code:08X}"
    else:
        yield "", row["handler_ids"].split("/")[1]


def declarations(index):
    declared, stamps = {}, {}
    for row in records(index):
        token = row["tokens"]
        if row["module"] != "System.Private.CoreLib":
            continue
        related = token in (SLICE, CONVERT, OBJECT, OVERRIDE) or token in SERVICES
        if not related and not row["handler_ids"].startswith("Interpolated/"):
            continue
        check(token not in declared, "duplicate interpolation declaration")
        declared[token] = row
        if token == OVERRIDE:
            continue
        name, signature = row["name"], row["signature"]
        if token == TEXT:
            check(name == "Text" and row["kind"] == "property" and signature.startswith("cc=28 "),
                  "expected the Text property")
            name, signature = "get_Text", "cc=20 " + signature[6:]
        for inst, sub in variants(row):
            stamp = binding(row["assembly_identity"], row["type"], name, signature, inst)
            check(stamp not in stamps, "ambiguous declaration signature")
            stamps[stamp] = Target(token, OVERRIDE if token == OBJECT else token, name, inst, stamp, sub)
    return declared, stamps


def constrain(app, visit):
    # The Object.ToString MemberRef is also used at unrelated sites. Read constrained.
    # and verify its actual TypeRef rather than assigning every use to this handler.
    _, label, opcode, operand, _, method = visit
    pos = int(label[3:], 16)
    code = app.method(method).code
    if pos < 6 or code[pos - 6:pos - 4] != b"\xfe\x16":
        return False
    token = int.from_bytes(code[pos - 4:pos], "little")
    if token >> 24 != 1:
        return False
    scope, name, ns = app.row(1, token & 0xffffff)
    if (app.string(ns), app.string(name)) != ("System.Runtime.CompilerServices",
                                             "DefaultInterpolatedStringHandler"):
        return False
    check(scope & 3 == 2 and app.string(app.row(35, scope >> 2)[6]) == "System.Runtime"
          and opcode == "6F" and app.reference(operand) == ("ToString", "20000e", ""),
          "wrong constrained override")
    return True


def collect_sites(app, stamps):
    selected = {}
    for site in records(INVENTORY):
        target = stamps.get(site["binding"])
        if target is None:
            continue
        visit = tuple(site[key] for key in TRACE)
        if target.slot == OBJECT and not constrain(app, visit):
            continue
        operand = visit[3]
        name, _, spec = app.reference(operand)
        check(name == target.name, "different MemberRef")
        if target.instantiation.startswith("method<"):
            arg = target.instantiation[7:-1]
            check(spec == f"0a01{PRIMITIVES.index(arg) + 2:02x}", "wrong MethodSpec")
        elif target.method in (SLICE, CONVERT):
            coded = app.row(10, int(operand[2:], 16))[0]
            check(coded & 7 == 4, "Span owner is not a TypeSpec")
            blob = app.blob(app.row(27, coded >> 3)[0]).hex()
            arg = target.instantiation.split("<", 1)[1][:-1]
            element = ("118459" if arg == "valuetype [System.Runtime]System.Range"
                       else f"{PRIMITIVES.index(arg) + 2:02x}")
            check(blob == "1511836d01" + element, "wrong closed Span TypeSpec")
        key = ("\t".join(visit) + "\n").encode()
        check(key not in selected, "duplicate site")
        selected[key] = target, visit
    return selected


def match_route(target, visit, old, new):
    token = target.method
    check(old[1] == new[1] and old[4:] == new[4:] == visit[4:], "moved dispatch")
    if token == SLICE:
        check(old == new and old[2] in OUTCOME and old[3] == SLICE, "changed prior Slice")
        return
    check(old[0] == visit[0] and NATIVE.fullmatch(old[2]), "missing native predecessor")
    if target.handler:
        check(old[2:4] == ("10099", target.handler), "wrong interpolation sub-ID")
    if token in ROOTS:
        check(new[2:4] == ("20000", token), "wrong managed entry")
    else:
        check(old == new, "lost native control")
    if token == CONVERT:
        arg = target.instantiation.split("<", 1)[1][:-1]
        check(arg in CONVERSIONS and old[2:4] == CONVERSIONS[arg][:2], "wrong closed conversion")


def observer(app, previous, first, second):
    visit = fields(previous, 6)
    before, after = fields(first, 6), fields(second, 6)
    check(before[:3] == after[:3] and before[4:] == after[4:] == visit[4:]
          and before[:2] == visit[:2] and visit[2] == "28"
          and OBSERVER.get(before[2]) == (before[3], after[3]), "unexplained predecessor change")
    actual_visit(app, visit, before)
    check(app.reference(visit[3])[0] == "UnsafeOnCompleted", "wrong observer target")
    return (*visit, before[2], before[3], after[3])


def collect(args, app, out):
    declared, stamps = declarations(args.index)
    selected = collect_sites(app, stamps)
    observations, bridge = defaultdict(list), []
    previous = None
    with (args.predecessor / "audit.tsv").open("rb") as base, (args.before / "audit.tsv").open("rb") as old, \
            (args.after / "audit.tsv").open("rb") as new:
        for n, (a, b, c) in enumerate(zip_longest(base, old, new), 1):
            check(a and b and c, "truncated dispatch stream")
            if a != b:
                check(previous and b == c, "overlapping predecessor change")
                bridge.append((n, *observer(app, previous, a, b)))
            if previous in selected:
                target, visit = selected[previous]
                left, right = fields(b, 6), fields(c, 6)
                actual_visit(app, visit, left)
                match_route(target, visit, left, right)
                key = (*visit, left[1], target.slot, target.method, target.instantiation,
                       target.stamp, *left[2:4], *right[2:4])
                observations[key].append(n)
            else:
                check(b == c and b"\t10099\t" not in b, "unattributed handler or new route")
            previous = b if a == b == c else None
    check(n == 2912342 and len(selected) == len(observations) == 494, "incomplete dispatch inventory")
    write_table(out, "observer-diff.csv", ("audit_row", *SITE, "handler", "y45_id", "ny3_id"), bridge)
    write_table(out, "calls.csv.gz", CALLS,
                ((*key, " ".join(map(str, rows))) for key, rows in sorted(observations.items())))
    return declared
