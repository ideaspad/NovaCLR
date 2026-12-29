"""Reconcile dispatch observations and static metadata in a separate output directory."""
import csv
import hashlib
import json
from collections import Counter, defaultdict
from pathlib import Path
import tempfile

from paths import Graph, impacts, observed_paths, verify_runtime
import baseline
import priority
from assign import ROOT, KEY, require, digest, check_input
from evidence import family_input, inventory
from compare_runs import managed_witnesses
from returns import reconcile, reconcile_linked
from mixed_returns import BIGMUL, NESTED_ONLY, ROOTS as MIXED_ROOTS

ARCHIVE = ROOT / "tests/compat/coverage"
VB = "Microsoft.VisualBasic.Core"
ORIGINALS = {("Microsoft.VisualBasic.Conversion", "Fix"), ("Microsoft.VisualBasic.Conversion", "Int"),
             ("Microsoft.VisualBasic.Strings", "Len")}

# TASK-054 frozen Windows inputs. A future capture needs its own reviewed snapshot.
INPUTS = {
    "scan.jsonl": "a9e110f854334214af53bb7b0d96fb3a9ae4acadec763ee6f0f6297dfa3d193d",
    "loads.csv": "737caae500b81111d6b389129792a06ac2b8438a34623fdea77e7bb658ee0509",
    "priority/audit.tsv": "ecbe34df2f52d97bf0499e2a6abd77d9045a12fb731233e73892a718e81f8186",
    "original.tsv": "4aae23e4c2006f7af5cae02b3703ae104487a60d05112cf9c94aa19c7b3405bf",
    "route-trace.tsv": "265a59c0ce6c7909b6fcd950802cda10b5747e6c0af36c23f6b16cd46c225c66",
}
PHASE1 = {
    **INPUTS,
    "loads.csv": "3a1111a712701994f8b86fcd1c25ec7036f0d6f9ca9cc2db7e3f9daaab050b95",
    "priority/audit.tsv": "c9176702afef3da5939c3f358de1fd4748d2c53314a602f2f46741aacd17ce56",
}

PHASE2 = {
    **PHASE1,
    "priority/audit.tsv": "b853e0575317ddc27e1d1bbd4d8d77fbe257b4ad10c6e3f5e839ef22294dab1c",
    "priority/managed.tsv": "c76c6a32821b0d5f25172bee850925b2043dbe279b227134da43ca1176b03c06",
}

PHASE3 = {
    **PHASE2,
    "priority/audit.tsv": "c35067b77da6d5b99a71c424dfcc14a508a243d8a2f659e80357fadbb26dd212",
    "priority/managed.tsv": "ddc83600e0d46054f112ac1cee4c3ba3624264140eb43cf7ccacac32fd7322d0",
}


VALUES = {
    **PHASE3,
    "priority/audit.tsv": "946596ef971dcce433e66e51a765fbe3a223d40cd259b9800fd255b9263858ea",
    "priority/managed.tsv": "0f8cad2d702536f9b065667e348c403e43e7420c34b8d6762da18cc72f6b9a1e",
}


SCALE = {
    **VALUES,
    "priority/audit.tsv": "d7f0071484734efa0d7589b4997a65312e0cc4ce9d36fb15d888b92a45feb88b",
    "priority/managed.tsv": "4f12a907c8fee0bf6fffa1e1c907d8d925572ec85ad33b1a27cb859a8b62d679",
}


MIXED = {
    **SCALE,
    "priority/audit.tsv": "74779e574b89bdb745e1c48aeb2a8b296f9456908cd50ed4197f869d5a55aeb6",
    "priority/managed.tsv": "8302c1339521d225a70bdb6dd6f75658a826dc741fd44d1bfbd8584fb0a8ace2",
}


SIGNED = {
    **MIXED,
    "priority/audit.tsv": "43e10217780b562ae2c5d4590389d2cbdefcf81627ee369a87436165f31ae8cb",
    "priority/managed.tsv": "c610008bc365b62fe5493e9210f8be64c338ad54283ddf67eb29fdf71958433b",
}


def check_builtin(root):
    enum = (root / "src/vm/typed/plan.h").read_text(encoding="utf-8").split(
        "enum class Builtin : uint16_t {")[1].split("};")[0]
    require(hashlib.sha256(enum.encode()).hexdigest() ==
            "8a59dea9c872ebcaa776f1656d7cff7f647a90ac9d790096832835c3b55ab6ac",
            "Builtin definition changed; capture requires review")


def check_capture(work):
    check_builtin(ROOT)
    batches = [INPUTS, PHASE1, PHASE2, PHASE3, VALUES, SCALE, MIXED, SIGNED]
    possible = batches
    for name in INPUTS:
        actual = digest(work / name)
        possible = [batch for batch in possible if batch[name] == actual]
        require(possible, f"wrong capture: {name}")
    sidecar = work / "priority/managed.tsv"
    present = sidecar.exists()
    possible = [batch for batch in possible if present == ("priority/managed.tsv" in batch)]
    require(possible, "unexpected or missing managed evidence")
    if present:
        actual = digest(sidecar)
        possible = [batch for batch in possible if actual == batch["priority/managed.tsv"]]
        require(possible, "wrong managed evidence")
    require(len(possible) == 1, "ambiguous capture")
    return batches.index(possible[0])


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        yield from csv.DictReader(stream)


def read_dispatch(work, *, order=None):
    summary = baseline.read_json(ARCHIVE / "priority-summary.json")
    for name, field in (("Priority.dll", "dll"), ("cases.tsv", "cases")):
        require(digest(work / name) == summary[field + "_sha256"], f"wrong {name}")
    expected = [f"PASS {entry} 5" for entry in summary["entries"]]
    expected.append("NovaCLR priority methods=7114 rows=35570 exceptions=0")
    require((work / "audit.log").read_text(encoding="utf-8").splitlines() == expected, "audit results")
    require(digest(work / "trace.tsv") == summary["trace_sha256"], "priority replay drift")
    names = (ROOT / "src/vm/typed/plan.h").read_text(encoding="utf-8").split(
        "enum class Builtin : uint16_t {")[1].split("};")[0]
    names = [name.strip() for name in names.strip().rstrip(",").split(",")]
    require(all(name.isidentifier() for name in names), "non-sequential Builtin table")
    hits = defaultdict(set)
    managed = defaultdict(set)
    visits = set()
    returns, unwinds = Counter(), Counter()
    previous = None
    with (work / "audit.tsv").open(encoding="utf-8") as stream:
        for line in stream:
            caller, site, op, token, entry, method = line.rstrip().split("\t")
            code = int(op, 16)
            if code < 65536:
                previous = (caller, site, op, token, entry, method)
                visits.add(previous)
                continue
            if code in (0x20000, 0x20001):
                require(previous and (site, entry, method) == (previous[1], previous[4], previous[5])
                        and previous[2] == "28" and previous[3].startswith("0A")
                        and token.startswith("06"), "unpaired original return")
                counter = unwinds if code == 0x20001 else returns
                key = entry, method, site, previous[3], token, caller
                counter[key] += 1
                if order is not None:
                    order.append((key, "unwind" if code == 0x20001 else "return"))
                managed[previous].add((caller, token))
                previous = None
                continue
            require(previous and (caller, entry, method) == (previous[0], previous[4], previous[5])
                    and previous[2] in ("28", "6F", "73") and 65536 < code < 65536 + len(names)
                    and int(previous[1][3:], 16) - int(site[3:], 16) in (0, 2, 6, 8),
                    "unpaired dispatch")
            hits[previous].add(names[code - 65536] + "/" + token)
            previous = None
    path = ARCHIVE / "priority-sites.csv"
    require(digest(path) == summary["sites_sha256"], "priority trace drift")
    result = defaultdict(dict)
    for row in rows(path):
        visit = tuple(row[k] for k in priority.TRACE)
        require(visit in visits, f"archived call not reached: {visit}")
        if visit in hits or visit in managed:
            key = (row["caller"] + "#" + row["method"], row["site"], row["opcode"], row["binding"])
            result[key][row["entry"]] = sorted(hits[visit]), managed[visit]
    require(result, "no builtin evidence")
    return result, returns, unwinds


def join(graph, ref, trace, loads, out, phase, targets, nested):
    check_input(ref / "reference")
    family_input(ref / "protected")
    scope = {False: inventory(ref / "reference/surface.jsonl", False)[0],
             True: inventory(ref / "protected/protected.jsonl", True)[0]}
    require(not (scope[True].keys() & scope[False].keys()), "overlapping scopes")
    evidence = managed_witnesses(ARCHIVE / "evidence.csv",
                                 baseline.read_json(ARCHIVE / "preflight-summary.json")["evidence_sha256"])
    roots, counts, handlers, failures = {}, Counter(overlap=0), Counter(), Counter()
    accounted, children = set(), set()
    with (out / "ledger.csv").open("x", encoding="utf-8", newline="") as dest:
        write = csv.writer(dest).writerow
        write(["task", "scope", *KEY, "indexed", "module", "tokens", "static", "load",
               "observed", "candidate", "handler_ids", "witness", "entries"])
        for protected, items in scope.items():
            for key, (task, _, _, _) in items.items():
                identity, owner, kind, name, sig = key
                assembly = identity.split(",")[0]
                module = graph.resolve(assembly, owner)
                nodes = graph.find(assembly, owner, kind, name, sig)
                bodies = [] if kind == "field" else [graph.methods[n][4] for n in nodes]
                static = ("field" if nodes else "unresolved") if not bodies else "+".join(sorted(set(bodies)))
                roots[key] = [] if kind == "field" else nodes
                status = loads.get(module, "UNKNOWN")
                direct = evidence.get(key, [])
                found, entries, witness = set(), set(), ""
                returned = set()
                for r in direct:
                    if r["source"] != "compat_priority":
                        continue
                    raw = priority.binding(*(r[k] for k in ("assembly_identity", "type", "member_ref",
                                                              "call_signature", "instantiation")))
                    matches = trace.get((r["caller"], r["site"], r["opcode"], raw), {})
                    for entry, (ids, originals) in matches.items():
                        returned.update(originals)
                        found.update(ids)
                        entries.add(entry)
                        witness = entry + " -> " + r["caller"] + "@" + r["site"] + "/" + raw
                stock = (module == VB and (owner, name) in ORIGINALS and
                         sig == "cc=00 arity=0 required=1 (Int32)->Int32")
                if stock:
                    require(status == "LOADED" and len(nodes) == 1 and static == "IL", "invalid stock target")
                    witness += " | original.tsv / original.log"
                node = nodes[0] if kind != "field" and len(nodes) == 1 else None
                actual = targets.get(node, set())
                if actual:
                    require(status == "LOADED" and static == "IL" and not found and node not in accounted,
                            "unloaded, mixed or ambiguous managed target")
                    accounted.add(node)
                    for entry, parent, caller, site in sorted(actual):
                        entries.add(entry)
                        if parent == "Priority":
                            require(returned, "missing managed MemberRef witness")
                        else:
                            witness += f"{entry} -> {parent}#{caller}@{site} -> {module}#{node[1]}"
                if returned:
                    require(node and (actual if phase >= 2 else stock), "unexpected original execution")
                    method = graph.methods[node]
                    require(returned == {(method[0] + "::" + method[1], node[1])},
                            "managed return does not match declaration")
                    witness += " | external IL " + node[1]
                if stock and phase:
                    require(returned and not found, "missing migrated caller or stale builtin")
                within = nested.get(node, set())
                if within:
                    # An internal CoreLib call can reach an original method
                    # whose public MemberRef still takes a native path.
                    require(status == "LOADED" and static == "IL" and node not in children,
                            "ambiguous nested execution")
                    children.add(node)
                    entries.update(item[0] for item in within)
                    entry, parent, caller, site = min(within)
                    witness += f" | nested {entry} -> {parent}#{caller}@{site} -> {module}#{node[1]}"
                observed = observed_paths(static, found, stock or actual or within)
                candidate = ""
                if "NATIVE" in observed:
                    candidate = "review_boundary"
                    if kind in ("method", "constructor") and static == "IL" and not graph.methods[nodes[0]][6]:
                        candidate = "review_managed_body"
                        handlers.update(set(x.split("/")[0] for x in found))
                if status == "LOAD_REJECTED" and nodes:
                    failures[module] += 1
                counts.update(observed)
                if len(observed) > 1:
                    counts["overlap"] += 1
                counts["mapped" if nodes else "unresolved"] += 1
                if candidate:
                    counts[candidate] += 1
                write([task, "protected" if protected else "public", *key, int(bool(direct)), module,
                       " ".join(n[1] for n in nodes), static, status, "+".join(observed), candidate,
                       " ".join(sorted(found)), witness, len(entries)])
    require(accounted == targets.keys(), "unreconciled managed targets")
    if phase in (3, 4, 5, 6, 7):
        private = set(nested) - children
        # The same Decimal.Abs body is both a Priority target and a child of
        # Math.Abs. Its private value constructor is a frame, never a service.
        if phase in (4, 5, 6, 7):
            core = "System.Private.CoreLib"
            ctor, absolute = (core, "06000398"), (core, "06000420")
            require({absolute, (core, "06000636"), (core, "06000417")} <= targets.keys()
                    and absolute in children and ctor in private and ctor not in targets
                    and graph.methods[ctor][:2] == ["System.Decimal", ".ctor"],
                    "unexpected Decimal target partition")
            private.remove(ctor)
        if phase in (5, 6, 7):
            # Only the two Clamp roots retire native dispatch. Five public
            # declarations also run as nested IL while retaining direct C++ paths.
            roots_scale = {(core, token) for token in ("06000416", "06000653")}
            mixed = {(core, token) for token in ("060003F1", "060003F3", "0600063A", "0600063E", "06001CD9")}
            inner = {(core, token) for token in ("0600044B", "0600044E", "0600045C", "06000473", "06000474",
                                                "0600063C", "06000699")}
            if phase in (6, 7):
                # UInt32 BigMul is now both a direct root and a Decimal child.
                # Equal floating values visit IsNegative and signed conversions.
                mixed.remove((core, BIGMUL))
                promoted = {(core, t) for t in MIXED_ROOTS}
                signed = {(core, t) for t in NESTED_ONLY}
                # The signed methods stay nested in Min/Max. Only the eighth capture
                # also proves all four direct routes from Priority.dll.
                direct_signed = signed if phase == 7 else set()
                require(promoted <= targets.keys() and promoted <= children and signed <= children and
                        signed & targets.keys() == direct_signed, "wrong mixed target partition")
            require(roots_scale <= targets.keys() and mixed <= children and inner <= private
                    and roots_scale & children == {(core, "06000653")}
                    and not (mixed | inner) & targets.keys(), "unexpected Decimal.Clamp target partition")
            private -= inner
        direct, public, overlap = {
            3: (57, 36, 16), 4: (60, 37, 16), 5: (62, 43, 21), 6: (79, 47, 8), 7: (83, 47, 4)
        }[phase]
        helpers = {"ThrowNegateTwosCompOverflow", "ThrowMinMaxException", "get_Argument_MinMaxValue",
                   "get_Overflow_NegateTwosCompNum", "<CopySign>g__SoftwareFallback|55_0",
                   "<CopySign>g__SoftwareFallback|39_0"}
        require(len(private) == 6 and {graph.methods[n][1] for n in private} == helpers and
                len(children) == public and len(targets) == direct and counts["overlap"] == overlap,
                "unexpected nested target partition")
    require(len(roots) == 54602 and counts["ORIGINAL"] == (3, 3, 11, 75, 78, 85, 89, 89)[phase]
            and counts["NATIVE"] + counts["UNKNOWN"] + counts["ORIGINAL"] - counts["overlap"] == len(roots),
            "path totals")
    return roots, counts, handlers, failures


def report(work, runtime, ref, target):
    baseline.baseline(ROOT / "tests/compat")
    verify_runtime(runtime)
    require(not target.exists(), "output already exists")
    phase = check_capture(work)
    order = []
    trace, dispatch, unwinds = read_dispatch(work / "priority", order=order)
    require(phase in (3, 4, 5, 6, 7) or not unwinds, "unexpected unwind records")
    graph = Graph(work / "scan.jsonl")
    loads, modules = {}, {}
    for row in rows(work / "loads.csv"):
        module = row["file"][:-4]
        require(module in graph.modules and module not in loads and row["sha256"] == digest(runtime / row["file"])
                and row["phase"] in ("LOADED", "LOAD_REJECTED")
                and row["diagnostic"].startswith("load failed status=" if row["phase"] == "LOAD_REJECTED"
                                                 else "AuditOnlyMissingType::NoSuchMethod resolve failed status=4"),
                "load identity mismatch")
        loads[module] = row["phase"]
        if row["phase"] == "LOADED":
            require(row["sha256"] not in modules, "ambiguous loaded image")
            modules[row["sha256"]] = module
    require(len(loads) == 172, "incomplete load attempts")
    targets, nested, activity = {}, {}, {}
    if phase >= 2:
        with (work / "priority/managed.tsv").open(encoding="utf-8", newline="") as stream:
            inputs = graph, digest(work / "priority/Priority.dll"), modules, csv.reader(stream, delimiter="\t")
            if phase == 2:
                targets = reconcile(*inputs, dispatch)
            else:
                targets, nested, activity = reconcile_linked(*inputs, dispatch, unwinds, order=order,
                                                             phase=phase)
    require((work / "original.log").read_text(encoding="utf-8").splitlines() == [
        "PASS Microsoft.VisualBasic.Conversion::Fix 5", "PASS Microsoft.VisualBasic.Conversion::Int 5",
        "PASS Microsoft.VisualBasic.Strings::Len 5", "NovaCLR priority methods=3 rows=15 exceptions=0"],
        "missing original execution")
    require((work / "original.tsv").read_text().splitlines() == (work / "vb-oracle.tsv").read_text().splitlines(),
            "stock reference drift")
    with tempfile.TemporaryDirectory(dir=target.parent) as temp:
        out = Path(temp) / "report"
        out.mkdir()
        stats = graph.link(out)
        roots, counts, handlers, failures = join(graph, ref, trace, loads, out, phase, targets, nested)
        if phase in (3, 4, 5, 6, 7):
            (out / "linked.json").write_text(json.dumps(activity, indent=2, sort_keys=True) + "\n",
                                              encoding="utf-8", newline="\n")
        # "Leaf" only excludes InlineMethod and calli sites. Field access, GC,
        # initialization, exceptions and unsupported instructions still need proof.
        nonleaf = {edge[0] for edge in graph.calls}
        candidates = []
        for row in rows(out / "ledger.csv"):
            if row["candidate"] == "review_managed_body":
                node = row["module"], row["tokens"]
                row["il_bytes"] = graph.methods[node][7]
                row["has_call_site"] = int(node in nonleaf)
                candidates.append(row)
        candidates.sort(key=lambda r: (r["load"] != "LOADED", r["has_call_site"], r["il_bytes"],
                                       r["module"], r["tokens"]))
        with (out / "migration.csv").open("x", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=list(candidates[0]))
            writer.writeheader()
            writer.writerows(candidates)
        with (out / "methods.csv").open("x", encoding="utf-8", newline="") as stream:
            write = csv.writer(stream).writerow
            write(["module", "mvid", "type", "name", "signature", "token", "body", "import",
                   "intrinsic_attribute", "size", "static"])
            for node, method in graph.methods.items():
                write([node[0], graph.modules[node[0]], *method])
        boundaries = {n for n, m in graph.methods.items() if m[4] in ("PInvoke", "InternalCall", "QCall", "NoBody")
                      or m[6]}
        affected = impacts(roots, graph.edges, boundaries)
        with (out / "boundaries.csv").open("x", encoding="utf-8", newline="") as stream:
            write = csv.writer(stream).writerow
            write(["direct_static_reach", "module", "mvid", "type", "name", "signature", "token",
                   "body", "import", "intrinsic_attribute", "size", "static"])
            for n in sorted(boundaries, key=lambda k: (-affected[k], k)):
                write([affected[n], n[0], graph.modules[n[0]], *graph.methods[n]])
        summary = dict(format=1, target="win-x64", patch="10.0.14", counts=counts,
                       edges=stats, loads=Counter(loads.values(), LOAD_REJECTED=0), rejected_scope=failures,
                       boundary_flags=Counter(m[4] for m in graph.methods.values()),
                       intrinsic_attributes=sum(m[6] for m in graph.methods.values()),
                       handlers=dict(handlers.most_common()), hashes={p.name: digest(p) for p in out.iterdir()})
        (out / "summary.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                          encoding="utf-8", newline="\n")
        out.rename(target)
    print(counts, stats, Counter(loads.values()), handlers.most_common(10), failures)

