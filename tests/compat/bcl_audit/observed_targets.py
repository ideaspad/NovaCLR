"""Cross-check CoreLib and VB execution against one frozen Priority declaration ledger.

Use observed_targets_metadata.py once to prepare the metadata. Then from the root:
python -B tests/compat/bcl_audit/observed_targets.py --metadata SCANS --input PRIOR
    --runtime FX --capture CAPTURE --index LEDGER/declarations.csv --out FRESH
--verify ARCHIVE checks the tables only. The input ledger is never rewritten.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import tempfile

from observed_targets_bindings import Bindings, PRIORITY, declaration_map
from observed_targets_events import Observations, builtin_names, native_hits
from observed_targets_metadata import (CORE, CORE_SHA, SCANS, VB, VB_SHA, check_images, check_scans,
                                       digest, require, signed)
from priority_readonly import check_capture, ledger, rows


# Pin the index and both streams as a unit. A directory name is never evidence.
CAPTURES = {
    "W28b": ("b3c443f70755d0869800b03d8071c3050b8dce7fefa636dae07411c2e718aa4d",
             "a1854bafd5aaeab4fc1db889e3fcf97b8b373c18e7fe0d7edb6ce33d2352cd80",
             "459e513a3c15fa4d3396a0ddf7658aad91f7815f3d97eb2fcf74666a2dd2296a"),
    "Y33": ("e0e6fbe494cd5bd5231cb133f22575013467a41add28aa854ca7a07d7c9153f5",
            "f1fa42c7bd97d42651cc68f1d4b426b94e33533354a5116a1c95a8d24161aea4",
            "493c083382b076ae1d6b563f2f8ef0760ee7a7e23e6cf7bcd406b28ce0ce9d25"),
}
MANIFESTS = {
    "W28b": "eb64d3fddcf025167e6d031e93206d105d8e223b08d5736609188572b569e911",
    "Y33": "3401dbc86d27f04650aa2ab30af0cb9da15da80f45236224b009b4a290db7194",
}
STATES = ("NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN")
TOTALS = ("direct", "nested", "returned", "unwound", "legacy")
TABLES = ("changes.csv", "by-task.csv", "targets.csv", "edges.csv", "native.csv", "services.csv",
          "inputs.sha256")


def batch(index, capture):
    check_capture(capture)
    key = digest(index), digest(capture / "audit.tsv"), digest(capture / "managed.tsv")
    matches = [name for name, pair in CAPTURES.items() if pair == key]
    require(len(matches) == 1, "wrong or mismatched ledger and capture")
    return matches[0]


def totals(observed):
    by_node = defaultdict(Counter)
    for site, n in observed.visits.items():
        counts = by_node[site.node]
        counts["direct" if site.source == PRIORITY else "nested"] += n
        counts["returned" if site.outcome == "return" else "unwound"] += n
        if site.legacy:
            counts["legacy"] += n
    return by_node


def classify(table, owners, by_node, handlers):
    counts = defaultdict(Counter)
    for node, visits in by_node.items():
        if node in owners:
            counts[owners[node]].update(visits)
    changes = {}
    tasks = defaultdict(Counter)
    for i, row in enumerate(table):
        state, task = row["after"], row["task"]
        require(state in STATES and bool(row["handler_ids"]) == ("NATIVE" in state),
                f"inconsistent source {i + 2}")
        if i in counts:
            require(row["static"] == "IL", "managed observation without IL")
            checked = "NATIVE+ORIGINAL" if handlers.get(i) else "ORIGINAL"
            if state != checked:
                changes[i] = checked
        else:
            require("ORIGINAL" not in state, f"missing managed observation {row['module']} {row['tokens']}")
        tasks[task]["declared"] += 1
        tasks[task]["ledger_" + state] += 1
        tasks[task]["checked_" + changes.get(i, state)] += 1
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return counts, changes, tasks


def native_evidence(table, owners, reviewed, hits):
    handlers = defaultdict(Counter)
    aliases = []
    for key, n in sorted(hits.items()):
        caller, site, _, operand, entry, method, handler, target = key
        module, token, types, methods = target
        i = owners.get(target[:2])
        if i in reviewed:
            handlers[i][handler] += n
        aliases.append(dict(entry=entry, caller=caller, method=method, site=site, operand=operand,
                            module=module, token=token, type_args=",".join(types),
                            method_args=",".join(methods), handler=handler, visits=n,
                            reviewed=int(i in reviewed)))
    for i in reviewed:
        row = table[i]
        expected = set(row["handler_ids"].split())
        require(not expected or expected == set(handlers[i]),
                f"wrong native handler evidence {row['module']} {row['tokens']}: {handlers[i]}")
    return aliases, handlers


def compare(table, bindings, observed, capture, out):
    owners = declaration_map(bindings.graph, table)
    by_node = totals(observed)
    # An ORIGINAL ledger row may hide native calls on a different closed
    # receiver. Inspect every observed declaration in both directions.
    nodes = by_node.keys() & owners.keys()
    reviewed = {owners[node] for node in nodes}
    sites = bindings.native_sites(nodes)
    with (capture / "audit.tsv").open("rb") as stream:
        hits = native_hits(stream, sites, builtin_names(), bindings.callers)
    aliases, handlers = native_evidence(table, owners, reviewed, hits)
    counts, changes, tasks = classify(table, owners, by_node, handlers)
    fields = ["task", "scope", "assembly_identity", "type", "kind", "name", "signature", "module",
              "tokens", "handler_ids"]
    ledger.write(out / "changes.csv", [*fields, "ledger", "checked", *TOTALS, "native", "observed_handlers"],
                 ({**{k: table[i][k] for k in fields}, "ledger": table[i]["after"], "checked": checked,
                   **{k: counts[i][k] for k in TOTALS}, "native": handlers[i].total(),
                   "observed_handlers": " ".join(sorted(handlers[i]))}
                  for i, checked in changes.items()))
    columns = ["declared", *(prefix + state for prefix in ("ledger_", "checked_") for state in STATES)]
    ledger.write(out / "by-task.csv", ["task", *columns],
                 ({"task": task, **{k: row[k] for k in columns}} for task, row in sorted(tasks.items())))
    ledger.write(out / "native.csv", ["entry", "caller", "method", "site", "operand", "module", "token",
                                       "type_args", "method_args", "handler", "visits", "reviewed"], aliases)
    detail_tables(bindings, observed, table, owners, by_node, changes, reviewed, out)
    print("observed declarations", len(counts), "changes", len(changes), "checked", dict(tasks["TOTAL"]))


def detail_tables(bindings, observed, table, owners, by_node, changes, reviewed, out):
    targets = []
    for node, count in sorted(by_node.items()):
        owner, name, signature = bindings.graph.methods[node][:3]
        i = owners.get(node)
        state = table[i]["after"] if i is not None else ""
        targets.append(dict(module=node[0], token=node[1], type=owner, name=name, signature=signature,
                            task=table[i]["task"] if i is not None else "", ledger=state,
                            checked=changes.get(i, state), **{k: count[k] for k in TOTALS}))
    ledger.write(out / "targets.csv", ["module", "token", "type", "name", "signature", "task",
                                        "ledger", "checked", *TOTALS], targets)
    edges = Counter()
    for visit, n in observed.visits.items():
        if visit.source == PRIORITY and owners.get(visit.node) not in reviewed:
            continue
        module, token, types, methods = visit.target
        edges[(visit.entry, visit.source, visit.caller, visit.site, visit.operand, module, token,
               ",".join(types), ",".join(methods), visit.outcome, int(visit.legacy))] += n
    fields = ["entry", "source", "caller", "site", "operand", "module", "token",
              "type_args", "method_args", "outcome", "legacy"]
    ledger.write(out / "edges.csv", [*fields, "visits"],
                 (dict(zip(fields, key), visits=n) for key, n in sorted(edges.items())))
    ledger.write(out / "services.csv", ["module", "token", "name", "type_args", "method_args", "visits"],
                 (dict(module=module, token=token, name="::".join(bindings.graph.methods[module, token][:2]),
                       type_args=",".join(types), method_args=",".join(methods), visits=n)
                  for (module, token, types, methods), n in sorted(observed.services.items())))


def manifest(folder):
    return "".join(f"{digest(folder / name)}  {name}\n" for name in TABLES).encode()


def verify(folder):
    path = folder / "outputs.sha256"
    require(path.read_bytes() == manifest(folder), "changed comparison table")
    matches = [key for key, expected in MANIFESTS.items() if digest(path) == expected]
    require(len(matches) == 1, "unreviewed archive")
    return matches[0]


def generate(args):
    require(not args.out.exists(), "output already exists")
    key = batch(args.index, args.capture)
    check_images(args.input, args.runtime)
    bindings = Bindings(args.metadata)
    table = list(rows(args.index))
    require(len(table) == 54602, "wrong declaration count")
    observed = Observations(bindings)
    observed.capture(args.capture)
    print(key, "IL visits", observed.visits.total(), "services excluded", observed.services.total(),
          "fault events", dict(observed.faults), flush=True)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "comparison"
        folder.mkdir()
        compare(table, bindings, observed, args.capture, folder)
        require(batch(args.index, args.capture) == key, "capture changed during replay")
        check_images(args.input, args.runtime)
        check_scans(args.metadata)
        inputs = {**signed.INPUTS, **SCANS, CORE + ".dll": CORE_SHA, VB + ".dll": VB_SHA,
                  "plain.log": signed.RESULT, "audit.log": signed.RESULT}
        inputs.update(zip(("declarations.csv", "audit.tsv", "managed.tsv"), CAPTURES[key]))
        (folder / "inputs.sha256").write_bytes(
            "".join(f"{sha}  {name}\n" for name, sha in sorted(inputs.items())).encode())
        (folder / "outputs.sha256").write_bytes(manifest(folder))
        print("manifest", digest(folder / "outputs.sha256"))
        require(verify(folder) == key, "wrong comparison archive")
        folder.rename(args.out)
    print("PASS Priority target comparison", key)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    fields = ("input", "runtime", "metadata", "capture", "index", "out")
    for flag in (*fields, "verify"):
        parser.add_argument("--" + flag, type=Path)
    options = parser.parse_args()
    provided = [getattr(options, key) for key in fields]
    if options.verify and not any(provided):
        print("PASS archived comparison", verify(options.verify))
    elif not options.verify and all(provided):
        generate(options)
    else:
        parser.error("supply all replay inputs and --out, or only --verify")
