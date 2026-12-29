"""Join the comparison audit host's observations to existing Priority declarations.
The SDK clients are uninstrumented and never contribute managed-method claims.
"""
from collections import Counter, defaultdict
import csv
import re
import sys

from assign import KEY, ROOT, digest, require, write_csv
import priority

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events


EVIDENCE = ROOT / "tests/compat/coverage/evidence.csv"
REF_KEYS = ("assembly_identity", "type", "member_ref", "call_signature", "instantiation")
CLAIM_FIELDS = (*KEY, "task", "source", "caller", "site", "opcode", "member_ref",
                "call_signature", "instantiation")


def identity(trace):
    return trace[4], trace[5], trace[1], trace[3]


def audit_counts(path, entries, expected):
    calls, returns = Counter(), Counter()
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            trace = tuple(line.rstrip("\r\n").split("\t"))
            require(len(trace) == 6 and trace[4] in entries, "malformed audit row")
            if trace[2] in priority.OPS:
                calls[trace] += 1
            elif trace[2] in ("20000", "20001"):
                returns[trace] += 1
            else:
                require(re.fullmatch(r"1[0-9A-F]{4}", trace[2]), "unexpected audit opcode")
    require(set(calls) == expected, "changed observed Priority call site")
    return calls, returns


def direct_events(path, entries, dll, core, hits, returns):
    def rows(stream):
        for line in stream:
            row = tuple(line.rstrip("\r\n").split("\t"))
            require(len(row) in (8, 9) and row[0] in entries, "invalid linked row")
            require(row[1] in (dll, core) and row[5] == core, "unknown linked module")
            yield row

    events = defaultdict(Counter)
    targets = {}
    completed = Counter()
    with path.open(encoding="utf-8") as stream:
        # The existing parser checks nested callers, exceptions and exit order.
        # Only the fixture's own calls are joined to its declaration evidence.
        for frame in parse_events(rows(stream)):
            typed = isinstance(frame, LinkedFrame)
            row = frame.row if typed else frame
            entry, source, method, site, token, _, callee, name = row
            if source != dll:
                continue
            key = entry, method, site, token
            require(key in hits, "linked event has no matching direct Priority call")
            require(targets.setdefault(key, (callee, name)) == (callee, name),
                    "ambiguous direct linked target")
            action = frame.outcome if typed else "scalar"
            if typed:
                events[key]["enter"] += 1
            events[key][action] += 1
            op = "20001" if action == "unwind" else "20000"
            completed[name, site, op, callee, entry, method] += 1
    require(events and completed == returns, "incomplete linked returns")
    for key, counts in events.items():
        require(counts["scalar"] + counts["enter"] == hits[key], "linked call count mismatch")
    return events, targets


def claims(selected):
    stamps = priority.bindings(selected)
    mapped = {}
    with EVIDENCE.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["source"] != "compat_priority":
                continue
            binding = priority.binding(*(row[k] for k in REF_KEYS))
            stamp = row["caller"], row["site"], row["opcode"], binding
            if stamp in stamps:
                priority.check_claim(row, stamps)
                require(stamp not in mapped, "ambiguous declaration at observed call")
                mapped[stamp] = row
    return mapped


def verify(folder, entries, archived, dll, core, fixture_trace, declarations=None):
    selected = [r for r in archived if r["entry"] in entries]
    indices = {tuple(r[k] for k in priority.TRACE): r["binding"] for r in selected}
    expected = {tuple(r[k] for k in priority.TRACE) for r in priority.read_trace(fixture_trace)
                if r["entry"] in entries}
    calls, returns = audit_counts(folder / "audit.tsv", entries, expected)
    require(indices and indices.keys() <= calls.keys(), "missing bound call")
    hits = {identity(trace): calls[trace] for trace in indices}
    require(len(hits) == len(indices), "ambiguous call location")
    events, targets = direct_events(folder / "linked.tsv", entries, dll, core, hits, returns)
    mapped = claims(selected)
    rows, all_keys, linked_keys = [], set(), set()
    for trace, binding in sorted(indices.items()):
        caller, site, opcode, token, entry, method = trace
        claim = mapped.get((caller + "#" + method, site, opcode, binding))
        if claim is None:
            continue
        key = tuple(claim[k] for k in KEY)
        loc = identity(trace)
        counts = events.get(loc, Counter())
        callee, name = targets.get(loc, ("", ""))
        all_keys.add(key)
        if counts:
            linked_keys.add(key)
        rows.append((*(claim[k] for k in CLAIM_FIELDS), entry, token, binding, hits[loc],
                     callee, name, counts["enter"], counts["return"], counts["unwind"], counts["scalar"]))
    require(rows and linked_keys, "no matched priority declarations")
    write_csv(declarations or folder / "declarations.csv",
              (*CLAIM_FIELDS, "entry", "token", "binding", "observed_hits", "target_token",
               "target_name", "enter", "return", "unwind", "scalar_return"), rows)
    return {"site_scope": "comparison audit host only", "dispatch_sites": len(calls),
            "bound_sites": len(indices), "direct_link_sites": len(events),
            "matched_declarations": len(all_keys), "direct_link_declarations": len(linked_keys),
            "evidence_sha256": digest(EVIDENCE), "target_module_sha256": core}
