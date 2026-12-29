"""Attribute observed NY4 routes without altering any declaration ledger."""
from collections import Counter

from priority_joint import CORE_SHA, check
from interpolation_routes import SITE, OBJECT, OVERRIDE, CONVERT, CONVERSIONS, SLICE, SERVICES, ROOTS
from joint_report import records, write_table


PRIOR = {"06001E78": 1236, "06001CD8": 672, SLICE: 678}
NESTED = {"060082B8": 10, "060082B9": 45, "060082BA": 45,
          SLICE: 50, CONVERT: 50, "06001E78": 50, "06001CD8": 50}
HEADER = ("image", "method", "name", "signature_hex", "task", "kind", "y45_status", "observed",
          "ny3_interpolated", "ny4_interpolated", "direct_native_controls", "retained_managed_calls",
          "added_direct", "added_nested", "added_return", "added_service")


def reconcile(calls, roots):
    """Match each promoted visit to the exact row already proved by the joint stack replay."""
    pending = {int(row["audit_row"]): row for row in roots}
    check(len(pending) == 55, "wrong interpolation root count")
    positions = set()
    old, retained, native, closed, subs, slice_exits = (Counter() for _ in range(6))
    for row in calls:
        token = row["method"]
        before, after = (row["ny3_route"], row["ny3_id"]), (row["ny4_route"], row["ny4_id"])
        visits = list(map(int, row["audit_rows"].split()))
        check(visits and visits == sorted(set(visits)) and 0 < visits[0] <= visits[-1] <= 2912342
              and not positions.intersection(visits), "duplicate or invalid dispatch")
        positions.update(visits)
        count = len(visits)
        check(row["slot"] == (OBJECT if token == OVERRIDE else token), "wrong declared slot")
        if before[0] == "10099":
            old[token] += count
            if token in ROOTS:
                for n in visits:
                    root = pending.pop(n, None)
                    check(root and all(root[key] == row[key] for key in (*SITE, "dispatch_site", "method"))
                          and before == (root["old_handler"], root["old_id"]) and after == ("20000", token),
                          "wrong root binding or outcome")
                continue
            retained[token] += count
            subs[before[1]] += count
        elif token == SLICE:
            check(before[1] == SLICE, "different Slice")
            slice_exits[before[0]] += count
        elif token in SERVICES or token == CONVERT:
            check(before[0].startswith("1"), "unexpected managed sibling")
            native[token] += count
            if token == CONVERT:
                element = row["instantiation"].split("<", 1)[1][:-1]
                check(element in CONVERSIONS and before == CONVERSIONS[element][:2], "wrong direct closure")
                closed[element] += count
        else:
            raise ValueError("unrecognized call")
        check(before == after, "retained dispatch changed")
    check(not pending and len(positions) == 2987 and old - retained == ROOTS, "unmatched migration")
    check(old.total() == 1139 and retained.total() == 1084 and retained[OVERRIDE] == 5
          and len(subs) == 21 and len(retained) == 44, "wrong interpolation controls")
    check(closed == {key: value[2] for key, value in CONVERSIONS.items()}
          and native == {CONVERT: 1117, "060009AE": 48, "06008364": 5}, "wrong mixed controls")
    check(slice_exits == {"20000": 673, "20001": 5}, "wrong retained Slice controls")
    return old, retained, native


def classify(token, prior, direct, nested, returns, services, kept, native):
    check((prior, direct, nested, services) == (PRIOR.get(token, 0), ROOTS.get(token, 0),
          NESTED.get(token, 0), SERVICES.get(token, 0)) and returns == direct + nested,
          "wrong per-method tree attribution")
    if services:
        check(not returns and not kept, "cannot credit a service as an IL body")
        return "SERVICE"
    if returns:
        check(not kept, "unexpected direct interpolation fallback")
        if native or token == CONVERT:
            check(token == CONVERT and native == 1117, "unexpected mixed method")
            return "MIXED"
        return "RETAINED_AND_ADDED_IL" if prior else "ADDED_IL"
    check(kept and not native, "missing native attribution")
    return "CONSTRAINED_NATIVE" if token == OVERRIDE else "RETAINED_NATIVE"


def attribute(folder, core, declarations):
    joint = folder / "joint"
    old, kept, native = reconcile(records(folder / "calls.csv.gz"), records(joint / "roots.csv.gz"))
    nodes = {x["method"]: x for x in records(joint / "definitions.csv.gz")
             if x["image"] == CORE_SHA and (x["observation"] or int(x["added_service"]))}
    check(nodes.keys() == ROOTS.keys() | NESTED.keys() | SERVICES.keys(), "unreviewed tree targets")
    for member in (11, 12):
        coded = core.row(10, member)[0]
        check(coded & 7 == 4 and core.blob(core.row(27, coded >> 3)[0]).hex() == "1511871c0103",
              "expected Span<Char> in get_Text")
    check(core.type_name(0x71c >> 2) == "System.Span`1", "wrong Span TypeDef")
    output = []
    for token in sorted(nodes.keys() | old.keys()):
        method = core.method(token)
        node, row = nodes.get(token, {}), declarations.get(token, {})
        if row:
            member = "get_Text" if row["kind"] == "property" else row["name"]
            check(method.full_name == row["type"] + "::" + member, "wrong physical declaration")
        prior = int(node.get("retained_direct", 0)) + int(node.get("retained_nested", 0))
        counts = tuple(int(node.get("added_" + key, 0)) for key in ("direct", "nested", "return", "service"))
        status = classify(token, prior, *counts, kept[token], native[token])
        output.append((CORE_SHA, token, method.full_name, method.signature.hex(), row.get("task", ""),
                       row.get("kind", ""), row.get("after", ""), status, old[token],
                       kept[token], native[token], prior, *counts))
    write_table(folder, "attribution.csv", HEADER, output)
