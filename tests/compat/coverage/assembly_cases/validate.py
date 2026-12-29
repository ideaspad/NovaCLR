"""Join the observed AssemblyCases call sites to the precise missing reference declarations."""
from collections import Counter
import csv
import io
import json
import re

import gaps
from assign import KEY, digest, require
import priority

NAMES = ("Definition", "Isolated", "Missing", "Parsed", "Released", "Streams")
ENTRIES = tuple("AssemblyCases::" + name for name in NAMES)
SOURCE = "compat_assembly_cases"
TRACE = priority.TRACE
EVIDENCE = ("scope", *KEY, "task", "level", "case_task", "source", "caller", "site", "opcode",
            "member_ref", "call_signature", "instantiation")
SITES = (*TRACE, "binding", "member_ref", "call_signature", "reference_declaration",
         "reference_method", "handler", "operation", "calls", "first", "last")
BY_ENTRY = {
    "get_CultureName": (2, 2, 0, 1, 1, 0),
    "get_Version": (2, 2, 0, 1, 1, 0),
    "get_Location": (0, 2, 0, 0, 2, 0),
    "GetManifestResourceStream": (0, 4, 4, 0, 2, 2),
}


def rows_text(keys, rows):
    text = io.StringIO(newline="")
    writer = csv.DictWriter(text, fieldnames=keys, lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return text.getvalue().encode("utf8")


def outputs(folder):
    reference = (folder / "cases.tsv").read_text(encoding="utf8").splitlines()
    require(len(reference) == len(ENTRIES), "missing reference rows")
    for line, entry in zip(reference, ENTRIES):
        fields = line.split("\t")
        require(len(fields) == 7 and "::".join(fields[:2]) == entry, "reference entry mismatch")
        require(all(str(int(k)) == k and -(2**31) <= int(k) < 2**31 for k in fields[2:]), "invalid oracle row")
    for role in ("plain", "audit"):
        require(not (folder / (role + ".err")).stat().st_size, "host diagnostic")
        result = (folder / (role + ".log")).read_text(encoding="utf8")
        require(priority.check_pass(result) == list(ENTRIES)
                and len(result.splitlines()) == len(ENTRIES) + 1, "wrong host output")
    require((folder / "plain.log").read_bytes() == (folder / "audit.log").read_bytes(), "host mismatch")
    require(not (folder / "managed.tsv").stat().st_size, "unexpected BCL IL evidence")


def visited(raw):
    """Keep multiplicity separately from the distinct sites required by priority.join."""
    events = [tuple(line.split("\t")) for line in raw.splitlines()]
    require(all(len(row) == 6 and all(row) for row in events), "truncated audit row")
    visits, dispatch, hits = {}, {}, Counter()
    windows = {}
    i = 0
    while i < len(events):
        number, visit = i + 1, events[i]
        i += 1
        caller, offset, opcode, token, entry, method = visit
        require(opcode in ("28", "6F", "73"), "orphan or unsupported audit event")
        ident = entry, method, offset
        require(visits.setdefault(ident, visit) == visit, "inconsistent call at a single site")
        if token.startswith("06"):
            continue
        require(token.startswith("0A") and i < len(events), "missing external dispatch")
        route = events[i]
        i += 1
        require((route[0], route[1], *route[4:]) == (caller, offset, entry, method)
                and re.fullmatch("1[0-9A-F]{4}", route[2]) and re.fullmatch("[0-9A-F]{8}", route[3]),
                "wrong adjacent native dispatch")
        require(dispatch.setdefault(visit, route[2:4]) == route[2:4], "unstable handler")
        hits[visit] += 1
        windows.setdefault(visit, [number, number])[1] = number
    return [dict(zip(TRACE, v)) for v in visits.values()], dispatch, hits, windows


def match(calls, raw, pending):
    visits, routes, counts, windows = visited(raw)
    decoded, links = priority.join(calls, visits, ENTRIES)
    controlled = [row for row in calls if row.get("caller") == "AssemblyCases::Unexecuted"
                  and row.get("name") == "GetManifestResourceStream" and row.get("type") == gaps.ASSEMBLY]
    require(len(controlled) == 1 and "required=2 " in controlled[0]["signature"]
            and controlled[0] not in decoded, "unexecuted overload was lost or visited")
    lookup = {(item["assembly_identity"], item["type"], item["member_ref"], item["call_signature"]): key
              for key, item in pending.items()}
    references = {(call["method"], call["site"]): call for call in decoded}
    index = {}
    shown = []
    observed = Counter()
    for link in links:
        visit = tuple(link[:6])
        caller, offset, opcode, token, entry, method = visit
        row = references[method, offset]
        key = lookup.get(tuple(row[k] for k in ("identity", "type", "name", "signature")))
        if key is None:
            continue
        item = pending[key]
        require(opcode == "6F" and not row["instantiation"] and visit in routes, "wrong case path")
        observed[row["name"], entry] += counts[visit]
        first, last = windows[visit]
        shown.append(dict(zip(TRACE, visit), binding=link[6], member_ref=row["name"],
                          call_signature=row["signature"], reference_declaration=item["reference_declaration"],
                          reference_method=item["reference_method"], handler=routes[visit][0],
                          operation=routes[visit][1], calls=counts[visit], first=first, last=last))
        if key not in index:
            index[key] = dict(zip(KEY, key), scope=item["scope"], task=item["task"], level="MANAGED_CASE",
                              case_task="TASK-049", source=SOURCE, caller=caller + "#" + method,
                              site=offset, opcode=opcode, member_ref=row["name"], call_signature=row["signature"],
                              instantiation=row["instantiation"])
    require(index.keys() == pending.keys(), "some declarations have no observed call")
    expected = Counter({(name, entry): n * priority.SAMPLES for name, values in BY_ENTRY.items()
                        for entry, n in zip(ENTRIES, values) if n})
    require(observed == expected, "incorrect per-entry multiplicity")
    witnesses = priority.bindings(shown)
    for report in index.values():
        priority.check_claim(report, witnesses)
    return [index[k] for k in sorted(index)], shown


def project(folder, pending):
    outputs(folder)
    calls = json.loads((folder / "calls.json").read_bytes())
    index, sites = match(calls, (folder / "raw.tsv").read_text(encoding="utf8"), pending)
    evidence = rows_text(EVIDENCE, index)
    traces = rows_text(SITES, sites)
    counts = Counter()
    for row in sites:
        counts[row["member_ref"]] += row["calls"]
    data = {"source": SOURCE, "entries": len(ENTRIES), "samples": len(ENTRIES) * priority.SAMPLES,
            "declarations": len(index), "calls": dict(counts), "entry_sites": len(sites),
            "physical_sites": len({(s["method"], s["site"]) for s in sites}),
            "path": "native dispatch", "managed_bcl_frames": 0, "historical_index_changed": False,
            "image": digest(folder / "priority/AssemblyCases.dll")}
    return {"evidence.csv": evidence, "sites.csv": traces,
            "summary.json": (json.dumps(data, sort_keys=True, indent=2) + "\n").encode()}
