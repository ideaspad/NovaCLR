"""Offline replay of mixed public declarations from bcl-phase3 through bcl-signed.

Run from the NovaCLR root with --capture DIR --out NEW.csv. Optional --ledger FILE
cross-checks every declaration against the reviewed ledger for that exact capture.
Use --items NEW.csv from bcl-scale onward to split ReadOnlySpan.Item by closed receiver.
Optional --reader FILE re-decodes Priority.dll with a compiled coverage/Calls.cs
reader to prove that the closed receiver list is exhaustive.

direct_all, physical_sites and roots describe all matching direct native calls,
including callers other than the one chosen as the declaration's witness.
nested counts CoreLib-to-CoreLib IL entries, never service or return events.
The declaration's handler is its selected ledger witness. In the Item detail,
direct MemberRefs belong to Priority.dll and the nested MemberRef to CoreLib.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
if not (HERE / "report.py").is_file():
    sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
from report import ARCHIVE, ROOT, check_capture, digest, priority, require, rows
from linked_events import LinkedFrame, parse_events
from frozen import EVIDENCE
from mixed_returns import DEFINITIONS as MIXED_DEFS, ROOTS as PROMOTED, NESTED_ONLY, SITES as MIXED_SITES
from assign import write_csv
from scale_meta import CORE, CORE_SHA, DEFINITIONS, _SITES, _edge

STAGES = {3: "bcl-phase3", 4: "bcl-values", 5: "bcl-scale", 6: "bcl-mixed", 7: "bcl-signed"}
FIELDS = ("wave", "task", "module", "type", "name", "signature", "token", "handler")
METRICS = ("direct_all", "witness", "nested", "physical_sites", "roots")
ITEM = "06001CD9"
RUNTIME = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
# Closed receivers read from the pinned Priority.dll using coverage/Calls.cs.
# The site archive contains hashes of these exact TypeSpec strings. Some of
# these handlers also serve writable Span<T>, which has a different owner.
ITEMS = {
    "Byte": "Binary/000D0000",
    "Char": "CharSpan/00000007",
    "Int32": "SpanItem/00000000",
    "Object": "ReferenceSpan/00000007",
    "Single": "SingleBuffer/00000004",
    "String": "ReferenceSpan/00000007",
    "class [System.Runtime]System.Threading.Tasks.Task": "TaskSpan/00000006",
    "class [System.Runtime]System.Threading.Tasks.Task`1<Int32>": "TaskSpan/00000006",
    "valuetype [System.Runtime]System.GCGenerationInfo": "MemoryStatistics/00000011",
    "valuetype [System.Runtime]System.TimeSpan": "MemoryStatistics/00000011",
}


def key(row):
    return row["task"], row["type"], row["name"], row["signature"]


def apply_mixed(originals, changes, *, signed=False):
    # The 17 promotions introduce four helpers with nested IL and native
    # callers. Only the following capture promotes those four direct calls.
    promoted, added = (NESTED_ONLY, frozenset()) if signed else (PROMOTED, NESTED_ONLY)
    previous = {r["token"]: r for r in originals}
    require(len(originals) == len(previous) and promoted <= previous.keys(), "wrong prior mixed set")
    revised = [r for r in originals if r["token"] not in promoted]
    seen = set()
    for r in changes:
        token = r["tokens"]
        require(token not in seen and token in promoted | added and r["module"] == CORE
                and tuple(r[k] for k in ("type", "name", "signature")) == MIXED_DEFS[token][:3],
                "unexpected mixed transition or overload")
        seen.add(token)
        if token in promoted:
            if signed:
                require(r["candidate_before"] == previous[token]["candidate_before"], "wrong signed candidate")
            require(key(previous[token]) == key(r) and previous[token]["handler"] == r["handler_ids_before"]
                    and r["before"] == "NATIVE+ORIGINAL" and r["after"] == "ORIGINAL"
                    and not r["handler_ids_after"], "wrong mixed promotion")
        else:
            require(token not in previous and r["before"] == "NATIVE" and r["after"] == "NATIVE+ORIGINAL"
                    and r["handler_ids_before"] == r["handler_ids_after"] and r["handler_ids_after"],
                    "wrong nested signed path")
            revised.append(dict(r, wave="", token=token, handler=r["handler_ids_after"]))
    require(seen == promoted | added, "missing mixed transition")
    return revised


def declarations(phase, ledger):
    folder = EVIDENCE / STAGES[phase]
    summary = json.loads((folder / "summary.json").read_bytes())
    result = list(rows(EVIDENCE / "bcl-phase3/mixed.csv"))
    require(len(result) == 16, "unexpected original mixed surface")
    if phase >= 5:
        for r in rows(EVIDENCE / "bcl-scale/changes.csv"):
            if r["after"] != "NATIVE+ORIGINAL":
                continue
            require(r["before"] == "NATIVE" and r["handler_ids_before"] == r["handler_ids_after"],
                    "unexpected scale migration")
            # Keep the original wave assignments. No migration wave was assigned
            # to these five declarations in the historical input.
            result.append(dict(r, wave="", token=r["tokens"], handler=r["handler_ids_after"]))
    if phase >= 6:
        result = apply_mixed(result, rows(EVIDENCE / "bcl-mixed/changes.csv"))
    signed = {}
    if phase == 7:
        changes = list(rows(folder / "changes.csv"))
        result = apply_mixed(result, changes, signed=True)
        signed = {r["tokens"]: r for r in changes}
    methods = {r["token"]: r for r in result if r["module"] == CORE}
    require(len(methods) == len(result) == summary["counts"]["overlap"], "ambiguous mixed surface")
    if ledger:
        require(digest(ledger) == summary["hashes"]["ledger.csv"], "wrong ledger for capture")
        matched = set()
        for r in rows(ledger):
            token = r["tokens"]
            # Entries include both direct and nested roots. Compare against
            # the reviewed ledger, never the direct-only mixed site totals.
            if r["module"] == CORE and token in signed:
                change = signed.pop(token)
                require(key(r) == key(change) and r["observed"] == "ORIGINAL" and
                        not r["handler_ids"] and r["entries"] == change["entries"],
                        "wrong signed ledger record")
            if r["observed"] != "NATIVE+ORIGINAL":
                continue
            require(r["module"] == CORE and token in methods and token not in matched and
                    r["scope"] == "public" and r["static"] == "IL" and r["load"] == "LOADED" and
                    r["kind"] == ("property" if token == ITEM else "method") and
                    key(methods[token]) == key(r) and r["handler_ids"] == methods[token]["handler"],
                    "wrong mixed ledger record")
            methods[token]["identity"] = r["assembly_identity"]
            matched.add(token)
        require(not signed, "missing signed ledger record")
        require(matched == methods.keys(), "missing mixed ledger record")
    return methods


def bindings_for(methods):
    records = {key(r): r for r in methods.values()}
    require(len(records) == len(methods), "duplicate declaration key")
    bindings, marked = {}, {}
    evidence = ARCHIVE / "evidence.csv"
    expected = json.loads((ARCHIVE / "preflight-summary.json").read_bytes())
    require(digest(evidence) == expected["evidence_sha256"], "wrong evidence archive")
    for r in rows(evidence):
        if r["source"] != "compat_priority" or key(r) not in records:
            continue
        decl = records[key(r)]
        token = decl["token"]
        require(r["scope"] == "public" and r["opcode"] == "28" and
                r["assembly_identity"] == decl.get("identity", RUNTIME) == RUNTIME and
                token not in marked, "unexpected declaration witness")
        choices = {"": decl["handler"]}
        if token == ITEM:
            require(r["kind"] == "property" and r["member_ref"] == "get_Item" and
                    r["type"] == DEFINITIONS[ITEM][0] and r["name"] == "Item" and
                    r["signature"].startswith("cc=28 ") and
                    r["call_signature"] == "cc=20 " + r["signature"][6:] and
                    r["call_signature"].replace("[System.Runtime]", "[" + CORE + "]") == DEFINITIONS[ITEM][2],
                    "invalid Item property or accessor")
            choices = ITEMS
        else:
            require(r["kind"] == "method" and r["name"] == r["member_ref"] and
                    r["signature"] == r["call_signature"], "wrong method witness")
        for element, handler in choices.items():
            closed = f"valuetype [System.Runtime]{r['type']}<{element}>" if element else ""
            raw = priority.binding(r["assembly_identity"], r["type"], r["member_ref"], r["call_signature"], closed)
            require(raw not in bindings, "duplicate direct binding")
            bindings[raw] = token, element, handler
            if closed == r["instantiation"]:
                require(handler == decl["handler"], "wrong witness handler")
                marked[token] = r["caller"], r["site"], element
    require(methods.keys() == marked.keys(), "missing witness")
    return bindings, marked


def direct_visits(runs, bindings):
    summary = json.loads((ARCHIVE / "priority-summary.json").read_bytes())
    for file, field in ((runs / "Priority.dll", "dll"), (runs / "trace.tsv", "trace"),
                        (runs / "cases.tsv", "cases"), (ARCHIVE / "priority-sites.csv", "sites")):
        require(digest(file) == summary[field + "_sha256"], "wrong " + file.name)
    calls = {}
    for r in rows(ARCHIVE / "priority-sites.csv"):
        if r["binding"] in bindings:
            site = tuple(r[k] for k in priority.TRACE)
            require(site not in calls and site[2] == "28" and site[3].startswith("0A"), "bad site")
            calls[site] = bindings[r["binding"]]
    require(set(calls.values()) == set(bindings.values()), "missing closed direct binding")
    enum = (ROOT / "src/vm/typed/plan.h").read_text(encoding="utf8").split(
        "enum class Builtin : uint16_t {")[1].split("};")[0]
    names = [x.strip() for x in enum.strip().rstrip(",").split(",")]
    visits = Counter()
    pending = None
    with (runs / "audit.tsv").open("rb") as stream:
        for line in stream:
            if pending is not None:
                row = tuple(line.decode().rstrip().split("\t"))
                code = int(row[2], 16) - 65536
                require(0 < code < len(names) and row[:2] + row[4:] == pending[:2] + pending[4:] and
                        names[code] + "/" + row[3] == calls[pending][2], "wrong native pair")
                visits[pending] += 1
                pending = None
            elif b"\t28\t0A" in line:
                row = tuple(line.decode().rstrip().split("\t"))
                if row in calls:
                    pending = row
    require(pending is None and visits.keys() == calls.keys(), "unobserved direct site")
    return visits, calls


def verify_items(runs, reader, calls):
    # The same MemberRef can appear under more than one test entry. Compare
    # distinct observed locations and the full metadata identity at each.
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", reader, runs / "Priority.dll"],
                          check=True, stdout=subprocess.PIPE, timeout=120)
    actual = set()
    for line in proc.stdout.splitlines():
        if b"get_Item" not in line:
            continue
        row = json.loads(line)
        if row.get("type") != DEFINITIONS[ITEM][0] or row.get("name") != "get_Item":
            continue
        require(row["identity"] == RUNTIME and row["flags"] == 0 and row["suite"] == "priority" and
                row["signature"].replace("[System.Runtime]", "[" + CORE + "]") == DEFINITIONS[ITEM][2],
                "unexpected Item MemberRef")
        actual.add((row["caller"], row["site"], row["op"], row["token"], row["method"], row["instantiation"]))
    expected = {(site[0], site[1], site[2], site[3], site[5],
                 f"valuetype [System.Runtime]{DEFINITIONS[ITEM][0]}<{element}>")
                for site, (token, element, _) in calls.items() if token == ITEM}
    require(actual == expected, "Item MemberRefs differ from the closed receiver partition")


def nested_visits(capture, methods):
    core, = (r["sha256"] for r in rows(capture / "loads.csv")
             if r["phase"] == "LOADED" and r["file"] == CORE + ".dll")
    require(core == CORE_SHA, "wrong CoreLib identity")
    nested = Counter()
    with (capture / "priority/managed.tsv").open(encoding="utf8", newline="") as stream:
        for frame in parse_events(csv.reader(stream, delimiter="\t")):
            if not isinstance(frame, LinkedFrame):
                continue
            for event in frame.events():
                _, source, caller, site, operand, target, token, name = event.row
                if target == core and token in methods:
                    decl = methods[token]
                    if token in NESTED_ONLY:
                        edge = MIXED_SITES.get((caller, int(site[3:], 16)))
                        require(edge == ("call", operand, "", token) and name == "::".join(MIXED_DEFS[token][:2]),
                                "wrong nested signed edge")
                    elif token in DEFINITIONS:
                        require(_SITES.get(caller, {}).get(int(site[3:], 16)) == token and
                                operand == _edge(token)[1] and name == "::".join(DEFINITIONS[token][:2]),
                                "wrong scale edge or accessor")
                    else:
                        require(operand == token and name == decl["type"] + "::" + decl["name"],
                                "wrong original IL edge")
                    require(source == core and event.event in ("enter", "return"), "wrong nested event")
                    nested[token] += int(event.event == "enter")
    require(nested.keys() == methods.keys(), "missing mixed IL edge")
    return nested


def count(capture, output, ledger=None, items=None, reader=None):
    phase = check_capture(capture)
    require(phase in STAGES and (not (items or reader) or phase >= 5), "unsupported input stage or Item output")
    require(not output.exists() and (not items or (items.resolve() != output.resolve() and not items.exists())),
            "use distinct new output files")
    methods = declarations(phase, ledger)
    bindings, marked = bindings_for(methods)
    visits, calls = direct_visits(capture / "priority", bindings)
    if reader:
        verify_items(capture / "priority", reader, calls)
    nested = nested_visits(capture, methods)

    def metrics(sites, token, enters):
        total = sum(visits[s] for s in sites)
        witness = sum(visits[s] for s in sites if (s[0] + "#" + s[5], s[1], calls[s][1]) == marked[token])
        return total, witness, enters, len({(s[5], s[1]) for s in sites}), len({s[4] for s in sites})

    result, detail = [], []
    for token, r in methods.items():
        sites = [s for s in calls if calls[s][0] == token]
        values = metrics(sites, token, nested[token])
        require(values[1] and (not r["wave"] or values[1:3] ==
                (int(r["native_visits"]), int(r["nested_visits"]))), "mixed witness count differs")
        result.append([*(r[k] for k in FIELDS), *values])
        if token == ITEM:
            # Collect distinct physical sites and roots for the declaration
            # above. Closed receiver counts below need not be additive.
            for element, handler in ITEMS.items():
                group = [s for s in sites if calls[s][1] == element]
                member, = {s[3] for s in group}
                detail.append([token, element, member, handler, *metrics(group, token, 0)])
            detail.append([token, "UInt32", _edge(token)[1], "", *metrics([], token, nested[token])])
            require(tuple(sum(row[i] for row in detail) for i in range(4, 7)) == values[:3],
                    "Item partition differs")
    if items:
        write_csv(items, ("token", "element", "memberref", "handler") + METRICS, detail)
    write_csv(output, FIELDS + METRICS, result)
    print(f"PASS {STAGES[phase]} {len(result)} declarations, {sum(visits.values())} direct native calls, "
          f"{sum(row[-4] for row in result)} witness visits, {sum(nested.values())} nested IL entries, "
          f"{len({(s[5], s[1]) for s in calls})} physical sites, {len({s[4] for s in calls})} roots")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--ledger", type=Path)
    parser.add_argument("--items", type=Path)
    parser.add_argument("--reader", type=Path)
    options = parser.parse_args()
    count(options.capture, options.out, options.ledger, options.items, options.reader)
