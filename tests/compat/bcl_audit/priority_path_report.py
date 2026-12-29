"""Reconcile execution roles. Preserve native slots, services, old scalar returns and direct IL separately."""
from collections import Counter, defaultdict
import gzip

from priority_joint import CORE_SHA, check
from priority_path_controls import APPEND, PROPERTIES, ROOTS, SITE
from priority_virtual_calls import FAULT, SITES
from joint_report import records, write_table
from joint_stream import NATIVE
from linked_events import parse_events


EVENTS = ("direct", "nested", "return", "unwind", "service", "virtual", "implicit_fault")
GROUPS = {
    "060082BC": (10, 940, 950, 0, 174, 58, 0),
    "060082BD": (25, 1941, 1966, 0, 329, 103, 0),
    "060082BE": (5, 498, 503, 0, 116, 29, 0),
    "060082BF": (10, 960, 970, 0, 281, 44, 0),
    "06001ADD": (25, 765, 775, 15, 110, 85, 5),
    "06000888": (5, 30, 35, 0, 0, 0, 0),
    "06000889": (5, 30, 35, 0, 0, 0, 0),
}
NATIVE_GROUPS = {"IL": (33, 16061), "SERVICE": (17, 240), "SLOT": (3, 100), "CONTROL": (40, 974)}
VIRTUAL = ("caller", "site", "code", "slot", "slot_name", "target", "name", "signature", "dispatch", "visits")
COLUMNS = ("root", "method", *EVENTS)


def subtrees(folder, rules):
    counts, actual, totals = defaultdict(Counter), Counter(), defaultdict(Counter)
    with gzip.open(folder / "joint/events.tsv.gz", "rt", encoding="utf8") as f:
        for tree in parse_events((line.rstrip("\r\n").split("\t") for line in f), **rules):
            root = tree.row[6]
            check(root in ROOTS, "unexpected migrated root")
            for event in tree.events():
                row, kind = event.row, event.event
                method = row[6]
                check(row[5] == CORE_SHA, "wrong implementing image")
                if kind == "enter":
                    kind = "direct" if row == tree.row else "nested"
                    if row[4].startswith("06") and row[4] != method:
                        actual[(*row[2:5], method)] += 1
                        counts[root, method]["virtual"] += 1
                if kind == "unwind" and row == FAULT:
                    check(root == "06001ADD", "unrelated implicit fault")
                    counts[root, method]["implicit_fault"] += 1
                counts[root, method][kind] += 1
    check(actual == {(*k, tok): n for k, (tok, n) in SITES.items()}, "wrong virtual dispatches")
    rows = []
    for (root, method), hits in sorted(counts.items()):
        totals[root].update(hits)
        rows.append((root, method, *(hits[event] for event in EVENTS)))
    check({key: tuple(row[k] for k in EVENTS) for key, row in totals.items()} == GROUPS, "wrong subtree totals")
    return rows


def definitions(folder):
    relevant = {}
    for row in records(folder / "joint/definitions.csv.gz"):
        if int(row["added_direct"]) + int(row["added_nested"]) + int(row["added_service"]):
            check(row["image"] == CORE_SHA and row["method"] not in relevant, "wrong physical identity")
            relevant[row["method"]] = row
    return relevant


def controls(folder, physical):
    native, migrated, interpolation = defaultdict(Counter), Counter(), Counter()
    slots = {k[2] for k in SITES}
    for row in records(folder / "controls.csv.gz"):
        tok, handler, op = row["slot"], row["handler"], row["id"]
        count = int(row["visits"])
        check(0 < count <= int(row["last"]) - int(row["first"]) + 1, "wrong control range")
        if NATIVE.fullmatch(handler):
            check((handler, op) == (row["old_handler"], row["old_id"]), "unexpected native change")
            if tok in physical:
                group = "SERVICE" if int(physical[tok]["added_service"]) else "IL"
            else:
                group = "SLOT" if tok in slots else "CONTROL"
            native[group][tok] += count
            if handler == "10099":
                interpolation[tok, op] += count
                check(tok not in APPEND or row["instantiation"] != "0a0108", "unaccounted Int32")
        else:
            check(op == PROPERTIES.get(tok, tok) and op in ROOTS, "confused slot and implementation")
            visit = tuple(row[k] for k in SITE)
            migrated[(*visit, row["old_handler"], row["old_id"], handler, op)] += count
    roots = Counter(tuple(row[k] for k in (*SITE, "old_handler", "old_id", "outcome", "method"))
                    for row in records(folder / "joint/roots.csv.gz"))
    check(roots == migrated, "wrong root controls")
    check({k: (len(v), sum(v.values())) for k, v in native.items()} == NATIVE_GROUPS, "wrong mixed paths")
    check(sum(interpolation.values()) == 1034 and sum(n for (_, op), n in interpolation.items()
          if op == "00000028") == 92 and {k: native["IL"][k] for k in APPEND}
          == {"060082BC": 40, "060082BD": 15, "060082BE": 5, "060082BF": 0}, "wrong interpolation remainder")
    return native


def report(folder, core, declarations, skipped, rules):
    write_table(folder, "subtrees.csv.gz", COLUMNS, subtrees(folder, rules))
    physical = definitions(folder)
    native = controls(folder, physical)
    check(skipped == {"060006ED": 446}, "wrong visits without adjacent dispatch")
    rows = []
    for tok in sorted(set(physical).union(*(counts.keys() for counts in native.values()),
                                          {k[2] for k in SITES})):
        obs = physical.get(tok, {})
        prior = declarations.get(tok, {})
        values = [int(obs.get(k, 0)) for k in ("added_direct", "added_nested", "added_return",
                  "added_unwind", "added_service", "retained_direct", "retained_nested",
                  "retained_legacy", "retained_service")]
        check(not values[4] or not sum(values[:2]), "multiplexed added service")
        if obs:
            kind = "SERVICE" if values[4] else "IL"
        else:
            kind = "SLOT" if tok in {k[2] for k in SITES} else "CONTROL"
        mixed = native[kind][tok]
        if obs:
            check(int(obs["native_after"]) <= mixed, "lost original direct witness")
        rows.append((tok, core.method(tok).full_name, kind, prior.get("kind", ""), prior.get("after", ""),
                     *values, mixed, skipped[tok]))
    write_table(folder, "sources.csv", ("method", "name", "role", "y45_kind", "y45_state",
                "added_direct", "added_nested", "added_return", "added_unwind", "added_service",
                "retained_direct", "retained_nested", "retained_legacy", "retained_service",
                "native_witnesses", "without_adjacent_dispatch"), rows)
