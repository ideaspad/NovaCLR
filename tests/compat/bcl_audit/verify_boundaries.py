"""Read-only verification of reviewed bcl-mixed and bcl-signed reports, run at the NovaCLR root."""
from collections import Counter, defaultdict, deque
from pathlib import Path
import argparse
import csv
import hashlib
import tempfile
import json
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
from paths import digest, require, impacts
import report
from potential_graph import Potential, partition
from instances import Instances
from linked_events import parse_events, LinkedFrame
from returns import reconcile_linked

COVERAGE = Path("tests/compat/coverage")
# Keys are exact report bytes. All capture and event totals must agree with the same phase.
BATCHES = {
    "996ddc296e07bcff598d7df858d714bdc088c4ca4fd6982acdf298e43c185218": (6, "bcl-mixed"),
    "e31db595909a7cb5d4618576e6ef97ea1a97f25da9b8d2bf93013c50256a7a7e": (7, "bcl-signed"),
}
CATS = ("InternalCall", "QCall", "IL_Intrinsic", "PInvoke", "NoBody", "Abstract")
ROUTES = ("NATIVE", "NATIVE+ORIGINAL", "ORIGINAL", "UNKNOWN")


def reviewed_batch(fresh):
    base = fresh / "report"
    summary = base / "summary.json"
    key = digest(summary)
    require(key in BATCHES, "wrong batch")
    phase, label = BATCHES[key]
    require(digest(Path("docs/evidence") / label / "summary.json") == key, "wrong frozen BCL summary")
    for name, value in json.loads(summary.read_bytes())["hashes"].items():
        require(digest(base / name) == value, "report drift " + name)
    require(report.check_capture(fresh / "capture") == phase, "wrong capture for BCL summary")
    return key, phase


# The two Isa.dll files share names and method tokens; keep both probe reports
# tied to the reviewed Priority host pair, even for a historical --coverage.
COVERAGE_LOCKS = {
    6: "64d8fa194b2bb6aa5772ac288be8b44ebe40794bc6f47e376af0e192df507040",
    7: "49177356e8bc1f4e77048a674feced680030da86afa90a2fbe8787aa1956b5c3",
}


PROBE_FILES = ("delegate-refs.json", "explicit-refs.json", "isa-pointer-refs.json", "isa-refs.json",
               "numeric-refs.json", "priority-sites.csv", "priority-summary.json", "span-refs.json")
SIGNED = Path("docs/evidence/bcl-signed")
# The SDK fixtures and both hosts are pinned together. The current trace and
# binding table are also verified below, independently of the historical lock.
CURRENT_PROBES = "9237645ebef3c823e567cee0bc307932c9d6a6c64add2683f52fa42f4cb12b9f"


def probe_digest(files):
    require(all(path.is_file() for path in files.values()), "incomplete coverage batch")
    records = "".join(f"{digest(files[name])}  {name}\n" for name in PROBE_FILES)
    return hashlib.sha256(records.encode("ascii")).hexdigest()


def check_delegate_refresh(live, frozen):
    import delegate_refs
    current = delegate_refs.archived(live)
    previous = json.loads(frozen.read_bytes())
    summary = json.loads((COVERAGE / "priority-summary.json").read_bytes())
    require(all(current[key] == summary[key + "_sha256"] for key in ("native", "plain")),
            "different delegate capture")
    # Open instance cases have a new fixture digest. These probes still use the
    # original consumer, metadata, binding sites and verified invocation order.
    require(current.keys() == previous.keys() and
            all(current[k] == previous[k] for k in current if k not in ("inputs", "native", "plain")) and
            current["inputs"]["consumer"] == previous["inputs"]["consumer"],
            "different delegate capture")


def check_coverage(archive, phase):
    if archive is not None:
        supplied = {name: archive / name for name in PROBE_FILES}
        require(probe_digest(supplied) == COVERAGE_LOCKS.get(phase), "wrong coverage batch")
        return archive

    # Both captures produced exactly the same 90,922 rows. The shared CSV is
    # covered by each lock. No JSON or host identity is borrowed between runs.
    signed = {name: (COVERAGE if name.endswith(".csv") else SIGNED) / name for name in PROBE_FILES}
    require(probe_digest(signed) == COVERAGE_LOCKS.get(phase), "wrong coverage batch")
    current = {name: COVERAGE / name for name in PROBE_FILES}
    require(probe_digest(current) == CURRENT_PROBES, "wrong live coverage batch")
    check_delegate_refresh(current["delegate-refs.json"], signed["delegate-refs.json"])
    # Decode all live inputs, verify the host pair on every probe, and require
    # exact trace bindings. In particular, an archived source hash cannot stand
    # in for a changed NativeOps fixture.
    import evidence as probes
    probes.traced_sites(COVERAGE)
    return COVERAGE


def write(out, name, data):
    require(data and all(list(d) == list(data[0]) for d in data), "output shape changed")
    with (out / name).open("x", encoding="utf8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(data[0]), lineterminator="\n")
        w.writeheader()
        w.writerows(data)


def defs(row):
    return [] if row["kind"] == "field" else [(row["module"], t) for t in row["tokens"].split()]


def exclusive(row, methods):
    if not row["tokens"]:
        return "unresolved_" + row["kind"]
    if row["kind"] == "field":
        return "field"
    pairs = {(methods[n][4], methods[n][6]) for n in defs(row)}
    if row["kind"] in ("property", "event") and all(a == "IL" for a, _ in pairs):
        return "IL_accessors"
    return "+".join(sorted({partition(*pair) or "IL" for pair in pairs}))


def method_details(a, node):
    d = a.graph.methods[node[:2]]
    return dict(module=node[0], mvid=a.graph.modules[node[0]], token=node[1],
                owner=d[0], name=d[1], signature=d[2], body=d[4], intrinsic=d[6],
                type_args=",".join(node[2]), method_args=",".join(node[3]))


def union_v1(base, ledger, groups):
    # Keep the historical v1 definition-only projection separate, including the root itself.
    callers = defaultdict(list)
    for r in report.rows(base / "edges.csv"):
        if r["resolution"] == "direct":
            callers[tuple(r["target"].split(":"))].append((r["module"], r["caller"]))
    results = {}
    roots = list(map(defs, ledger))
    for k, group in groups.items():
        via = set(group)
        todo = deque(via)
        while todo:
            for caller in callers.get(todo.popleft(), ()):
                if caller not in via:
                    via.add(caller)
                    todo.append(caller)
        results[k] = {i for i, nodes in enumerate(roots) if any(n in via for n in nodes)}
    # Verify unions independently by condensing forward SCCs, with one sink per category.
    edges = defaultdict(list)
    for child, parents in callers.items():
        for parent in parents:
            edges[parent].append(child)
    for k, group in groups.items():
        for node in group:
            edges[node].append(k)
    counts = impacts(dict(enumerate(roots)), edges, groups.keys())
    require(all(len(results[k]) == counts.get(k,0) for k in groups), "v1 reverse/SCC mismatch")
    return results


def tables(base, audit, ledger, observed, service, original, native, out):
    methods = audit.graph.methods
    review = Counter((x["candidate"] or "-", exclusive(x, methods), x["observed"]) for x in ledger)
    by_path = []
    for cls, label in sorted(set(k[:2] for k in review)):
        by_path.append(dict(candidate=cls, static_category=label,
                            **{k: review[cls, label, k] for k in ROUTES}))
    require(sum(sum(line[k] for k in ROUTES) for line in by_path) == len(ledger), "route tally")
    write(out, "declarations.csv", by_path)
    groups = {k: {n for n, m in methods.items() if partition(m[4], m[6]) == k} for k in CATS}
    groups["attr_any"] = {n for n, m in methods.items() if m[6]}
    groups["primary_four"] = set().union(*(groups[k] for k in CATS[:4]))
    v1 = union_v1(base, ledger, groups)
    candidate = list(report.rows(base / "migration.csv"))
    roots = [(n[0], n[1], (), ()) for x in candidate for n in defs(x) if audit.shapes[n][:2] == [0, 0]]
    require(all(len(defs(x)) == 1 for x in candidate), "multiple candidate targets")
    reach = Potential(roots, audit.expand, 50000)
    masks = {key: {n for n in reach.hits if n[:2] in nodes} for key, nodes in groups.items()}
    candidates = []
    for k, group in groups.items():
        static = masks[k]
        matched = lambda values: {n for n in values if n[:2] in group}
        sv, il = matched(service), matched(original)
        nb = matched(native)
        direct = {i for i, row in enumerate(ledger) if any(n in group for n in defs(row))}
        dc = Counter(ledger[i]["observed"] for i in direct)
        vc = Counter(ledger[i]["observed"] for i in v1[k])
        candidates.append(dict(category=k, methoddefs=len(group),
            attr_marked=sum(bool(methods[n][6]) for n in group), declaration_direct=len(direct),
            declaration_direct_native=dc["NATIVE"] + dc["NATIVE+ORIGINAL"],
            declaration_direct_original=dc["ORIGINAL"] + dc["NATIVE+ORIGINAL"],
            declaration_direct_mixed=dc["NATIVE+ORIGINAL"], declaration_direct_unknown=dc["UNKNOWN"],
            static_v1_declarations=len(v1[k]), static_v1_unknown=vc["UNKNOWN"],
            potential_roots=reach.totals(static)[0], potential_instances=len(static),
            potential_methoddefs=len({n[:2] for n in static}),
            potential_service=len(static & sv), potential_il=len(static & il),
            potential_no_linked_event=len(static - sv - il),
            witness_native_instances=len(nb), witness_native_generic=sum(bool(n[2] or n[3]) for n in nb), potential_witness_native=len(static & nb),
            potential_without_linked_or_witness_native=len(static - sv - il - nb),
            potential_overlap_native_il=len(static & nb & il), potential_overlap_native_service=len(static & nb & sv),
            potential_measured_union=len(static & (sv | il | nb)),
            priority_services=sum(service[n] for n in sv), priority_service_instances=len(sv),
            priority_service_defs=len({n[:2] for n in sv}), priority_il_instances=len(il),
            missing_binding_total="UNKNOWN"))
    require(not (set(service) & set(original)), "service and IL intersection needs review")
    write(out, "categories.csv", candidates)
    grouped = set().union(*(masks[k] for k in CATS))
    write(out, "potential.csv", [
        dict(**method_details(audit, n), category=partition(methods[n[:2]][4], methods[n[:2]][6]),
             distinct_roots=reach.hits[n].bit_count(),
             witness_native=n in native, priority_services=service[n], priority_il=sum(original.get(n, {}).values()))
        for n in sorted(grouped)])
    return dict(declarations=len(ledger), routes=Counter(x["observed"] for x in ledger),
        unknown_by_kind=Counter(x["kind"] for x in ledger if x["observed"] == "UNKNOWN"),
        unmapped_by_route=Counter(x["observed"] for x in ledger if not x["tokens"]),
        unresolved_by_kind=Counter(x["kind"] for x in ledger if not x["tokens"]),
        methods=len(methods), body=Counter(m[4] for m in methods.values()),
        candidates=len(candidate), expanded=len(roots), open_roots=len(candidate) - len(roots),
        closed_nodes=len(reach.hits), direct_sites=len(reach.sites),
        stopped=Counter(s[2] for s in reach.stopped), all_flagged_and_bodyless=len(grouped),
        evidence=observed, missing_bindings={k: "UNKNOWN" for k in CATS[:4]},
        approved_hotspot_replacements="UNKNOWN", all_exception_only_declarations="UNKNOWN")

def native_hits(audit, ledger, trace, out):
    # Only the call identified by the frozen witness, never all extra instantiations or paths.
    from instances import arguments, PARAMETER, GENERIC
    source = Path("tests/compat/coverage/evidence.csv")
    managed = report.managed_witnesses(source,"dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a")
    matched = defaultdict(set)
    data = []
    for x in ledger:
        if x["candidate"] != "review_boundary":
            continue
        nodes = defs(x)
        if not any(partition(audit.graph.methods[n][4],audit.graph.methods[n][6]) in CATS for n in nodes):
            continue
        witnesses = managed[tuple(x[k] for k in report.KEY)]
        closed = set()
        found = set()
        evidence = Counter()
        for r in witnesses:
            if r["source"] != "compat_priority":
                continue
            raw = report.priority.binding(*(r[k] for k in ("assembly_identity","type","member_ref",
                                                          "call_signature","instantiation")))
            visits = trace.get((r["caller"],r["site"],r["opcode"],raw), {})
            ids = {v for names, _ in visits.values() for v in names}
            if not ids:
                continue
            found |= ids
            asm = r["assembly_identity"].split(",")[0]
            hits = audit.graph.find(asm,r["type"],"method",r["member_ref"],r["call_signature"])
            require(len(hits) == 1 and hits[0] in nodes, f"unresolved witness {x['name']} {hits}")
            n = hits[0]
            nt, nm = audit.shapes[n][:2]
            types, methods = (), ()
            spec = r["instantiation"]
            receiver, sep, suffix = spec.partition(" method<")
            if sep:
                require(suffix.endswith(">"), "incomplete generic method")
                methods = arguments(audit.graph.normalize(suffix[:-1]))
            elif spec.startswith("method<") and spec.endswith(">"):
                methods = arguments(audit.graph.normalize(spec[7:-1]))
                receiver = ""
            if receiver:
                m = GENERIC.fullmatch(receiver)
                require(m and m[1] == f"[{asm}]{r['type']}", f"wrong receiver {spec}")
                types = arguments(audit.graph.normalize(m[2]))
            require(types is not None and methods is not None and (len(types), len(methods)) == (nt, nm),
                    f"wrong arguments {spec} -> {types},{methods} expected {nt},{nm}")
            # Abstract witnesses identify the declared call target, never a concrete receiver.
            if any(PARAMETER.search(s) for s in types + methods):
                require(audit.graph.methods[n][4] == "Abstract", "open non-abstract witness")
                evidence["open_abstract"] += 1
                continue
            node = (*n,types,methods)
            require(len(closed) == 0 or node in closed, "additional closed witness requires review")
            matched[node].update(ids)
            closed.add(node)
            evidence["generic" if nt or nm else "non_generic"] += 1
        require(found == set(x["handler_ids"].split()), f"builtin witness drift {x['handler_ids']} != {found}")
        data.append(dict(task=x["task"],kind=x["kind"],module=x["module"],tokens=x["tokens"],
                         owner=x["type"],name=x["name"],signature=x["signature"],handler_ids=x["handler_ids"],
                         closed_tokens=" ".join(sorted({n[1] for n in closed})),
                         non_generic=evidence["non_generic"],generic=evidence["generic"],
                         open_abstract=evidence["open_abstract"],
                         instances=json.dumps(sorted(closed),separators=(",",":")),witness=x["witness"]))
    require(len(matched) == sum(bool(r["closed_tokens"]) for r in data), "unexpected witness alias")
    require(all(r["closed_tokens"] or r["open_abstract"] for r in data), "missing witness")
    write(out, "native-witnesses.csv", data)
    return set(matched)

def isa_history(ledger, audit, out, archive=COVERAGE):
    # Independent exception probes never establish execution in the main capture.
    import isa_refs
    import isa_pointer_refs
    summary = json.loads((COVERAGE / "preflight-summary.json").read_bytes())
    source = COVERAGE / "evidence.csv"
    require(digest(source) == summary["evidence_sha256"] ==
            "dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a", "historical evidence drift")
    key = lambda r: tuple(r[k] for k in ("scope","assembly_identity","type","kind","name","signature"))
    table = {key(row): row for row in ledger}
    require(len(ledger) == len(table), "duplicate declaration")
    sites = {}
    sources = Counter()
    priority, _ = report.priority.archived(archive)
    for module in (isa_refs, isa_pointer_refs):
        record = json.loads((archive / module.ARCHIVE.name).read_bytes())
        require(all(record[k] == priority[k + "_sha256"] for k in ("plain", "native")),
                "different historical ISA host batch")
        batch = module.check_record(record)
        for item in batch:
            k = (module.LABEL, item["caller"] + "#" + item["method"], item["site"], item["opcode"])
            require(k not in sites, "duplicate hardware site")
            sites[k] = item["binding"]
        sources[module.LABEL] = len(batch)
    known, evidence = set(), list(report.rows(source))
    for r in evidence:
        if r["source"] not in sources:
            continue
        k = tuple(r[t] for t in ("source", "caller", "site", "opcode"))
        require(sites.pop(k) == report.priority.binding(r["assembly_identity"],r["type"],r["name"],
                                                       r["signature"],""), "hardware binding drift")
        identity = key(r)
        d = table[identity]
        require(identity not in known and d["task"] == r["task"] == "TASK-034"
                and r["level"] == "MANAGED_CASE" and d["indexed"] == "1"
                and d["observed"] == "UNKNOWN" and d["kind"] == "method"
                and exclusive(d, audit.graph.methods) == "IL", "hardware site projection")
        known.add(identity)
    require(not sites and len(known) == sources.total(), "incomplete hardware projection")
    require(not any(key(r) in known and r["source"] not in sources for r in evidence),
            "other hardware evidence requires reassessment")
    groups = Counter()
    for row in ledger:
        if row["observed"] != "UNKNOWN":
            require(row["indexed"] == "1", "known unindexed execution")
            continue
        label = ("hardware_exception_archive" if key(row) in known else
                 "other_indexed" if row["indexed"] == "1" else "unindexed")
        groups[label, row["task"], row["kind"], row["static"]] += 1
    write(out, "unknown.csv", [dict(group=k[0],task=k[1],kind=k[2],static=k[3],declarations=count)
                               for k, count in sorted(groups.items())])
    totals = Counter()
    for k, count in groups.items():
        totals[k[0]] += count
    require(totals.total() == sum(r["observed"] == "UNKNOWN" for r in ledger), "unknown split incomplete")
    return dict(disabled_hardware_by_archive=sources, unknown_disjoint=totals)

def evidence(audit, cap, base, ledger, out, phase):
    path = cap / "priority"
    modules = {r["sha256"]: r["file"][:-4] for r in report.rows(cap / "loads.csv") if r["phase"] == "LOADED"}
    with (path / "managed.tsv").open(encoding="utf8") as f:
        rows = list(csv.reader(f, delimiter="\t"))
    priority_sha = digest(path / "Priority.dll")
    order = []
    trace, dispatch, unwinds = report.read_dispatch(path, order=order)
    _, _, verified = reconcile_linked(audit.graph, priority_sha,
                                        modules, rows, dispatch, unwinds, order=order, phase=phase)
    require(verified == json.loads((base / "linked.json").read_text(encoding="utf8")), "managed tally")
    original = defaultdict(Counter)
    service, throw = Counter(), Counter()
    all_root = defaultdict(Counter)
    linked_roots = defaultdict(Counter)
    context = defaultdict(Counter)
    service_roots = defaultdict(Counter)
    def identify(row, parent):
        n = modules[row[5]], row[6]
        require("::".join(audit.graph.methods[n][:2]) == row[7], "name drift")
        if parent is None:
            require(audit.shapes[n][:2] == [0, 0], "open root")
            return (*n, (), ())
        require((modules[row[1]], row[2]) == parent[:2], "caller mismatch")
        offset = int(row[3][3:], 16)
        hits = [t for pos, status, t in audit.expand(parent)
                if pos == offset and status == "direct" and t is not None and t[:2] == n]
        require(len(hits) == 1, f"unresolved {parent} -> {row} / {list(audit.expand(parent))}")
        return hits[0]
    def visit(item, root, status, parent=None):
        if not isinstance(item, LinkedFrame):
            if item.event == "throw":
                throw[parent] += 1
                return
            require(item.event == "service", "new event")
            n = identify(item.row, parent)
            service[n] += 1
            service_roots[n][root] += 1
        else:
            n = identify(item.row, parent)
            original[n][item.outcome] += 1
            for child in item.children:
                visit(child, root, status, n)
        context[n][status] += 1
    for item in parse_events(rows):
        if isinstance(item, LinkedFrame):
            n = identify(item.row, None)
            all_root[n][item.outcome] += 1
            linked_roots[n][item.outcome] += 1
            visit(item, n, item.outcome)
        else:
            n = identify(item, None)
            # Some historical returns are nested and carry a CoreLib caller.
            original[n]["legacy"] += 1
            context[n]["legacy"] += 1
            if item[1] == priority_sha:
                all_root[n]["legacy"] += 1
    public = defaultdict(list)
    for row in ledger:
        for n in defs(row):
            public[n].append(row)
    def exception_only(tally):
        return {n for n, outcomes in tally.items() if set(outcomes) == {"unwind"}}
    def row_for(n):
        d = original.get(n, Counter())
        return dict(**method_details(audit, n), publicly_mapped=len(public[n[:2]]),
                    legacy=d["legacy"], frame_returns=d["return"], frame_unwinds=d["unwind"],
                    root_returns=all_root.get(n, Counter())["return"],
                    root_unwinds=all_root.get(n, Counter())["unwind"],
                    service=service[n], throws=throw[n], only_in_unwound_roots=n in exception_only(context),
                    service_distinct_roots=len(service_roots[n]),
                    service_first_root_token=min((r[1] for r in service_roots[n]), default=""))
    write(out, "executed.csv", [row_for(n) for n in sorted(context)])
    all_defs = {n[:2] for n in original}
    il_return = {n[:2] for n, c in original.items() if c["return"] + c["legacy"]}
    il_decls = {i for i, row in enumerate(ledger) if set(defs(row)) & all_defs}
    declared_hits = {i for i, row in enumerate(ledger) if "ORIGINAL" in row["observed"]}
    require(il_decls == declared_hits, "public original projection")
    returned_decls = {i for i in il_decls if set(defs(ledger[i])) & il_return}
    require((sum(c["unwind"] for c in original.values()),sum(c["return"] for c in original.values()),
             sum(c["legacy"] for c in original.values()),service.total(),throw.total()) ==
            tuple(verified[k] for k in ["frames_unwound","frames_returned","legacy_returns","services","throws"]),
            "event totals")
    stats = dict(legacy_and_typed_original_defs=len(all_defs),
        original_instances=len(original), original_declarations=len(il_decls),
        original_declarations_only_unwind=len(il_decls - returned_decls),
        typed_root_instances=len(linked_roots), typed_roots_with_unwind=sum(c["unwind"]>0 for c in linked_roots.values()),
        typed_roots_only_unwind=len(exception_only(linked_roots)),
        typed_frames_only_unwind=len(exception_only(original)),
        original_instances_only_in_unwound_roots=len(exception_only(context) & set(original)),
        returned_originals_only_in_unwound_roots=sum(original[n]["return"] > 0 for n in exception_only(context) & set(original)),
        services=service.total(), service_defs=len({n[:2] for n in service}), service_instances=len(service),
        service_instances_only_in_unwound_roots=len(exception_only(context) & set(service)),
        service_events_only_in_unwound_roots=sum(service[n] for n in exception_only(context)),
        typed_root_instances_using_service=len(set().union(*[set(v) for v in service_roots.values()])),
        typed_root_instances_using_intrinsic_service=len(set().union(*[set(v) for n, v in service_roots.items()
            if audit.graph.methods[n[:2]][6]])))
    native = native_hits(audit, ledger, trace, out)
    return stats, service, original, native


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fresh", type=Path)
    parser.add_argument("shapes", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--coverage", type=Path,
                        help="complete eight-file archive (default: frozen bcl-signed probes)")
    args = parser.parse_args()
    base = args.fresh / "report"
    cap = args.fresh / "capture"
    require(not args.out.exists(), "refuse overwrite")
    key, phase = reviewed_batch(args.fresh)
    coverage = check_coverage(args.coverage, phase)
    audit = Instances(cap / "scan.jsonl", args.shapes)
    ledger = list(report.rows(base / "ledger.csv"))
    with tempfile.TemporaryDirectory(dir=args.out.parent) as workspace:
        staged = Path(workspace) / "report"
        staged.mkdir()
        history = isa_history(ledger, audit, staged, coverage)
        facts = evidence(audit, cap, base, ledger, staged, phase)
        data = tables(base, audit, ledger, *facts, staged)
        data.update(history)
        data["summary_sha256"] = key
        result = json.dumps(data, ensure_ascii=False, sort_keys=True, indent=2) + "\n"
        (staged / "summary.json").write_text(result, encoding="utf8", newline="\n")
        require(not args.out.exists(), "output already exists")
        staged.rename(args.out)
    print(result)


if __name__ == "__main__":
    main()

