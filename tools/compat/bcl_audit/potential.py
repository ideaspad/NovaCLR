"""Report static reach for candidate declarations from reviewed TASK-054 captures.

Run under Python 3.11+ with --scan scan.jsonl --shapes instances.jsonl --report REPORT --out NEW.
Inputs are read-only. No .NET SDK or VM runs. Exit 0 on a complete report, 1 on rejected
evidence or I/O failure, 2 on invalid arguments. The output format is documented in the
companion schema. This command cannot establish actual failures or missing bindings.
"""
import argparse
import ast
from collections import Counter, defaultdict
import csv
import hashlib
import json
from pathlib import Path
import sys
import tempfile

from frozen import reviewed_snapshot
from instances import Instances, PARAMETER
from potential_graph import Potential, compact, partition, require


# SHA-256 of the reviewed summary and its candidate-instance sample, in that order.
REVIEWED = {
    "bcl-scale": ("e2ee7a88cf677b25a322bd2c3785e37edc0e339974b1141946e978e8c61ca805",
                  "5034024cf268f8480724be75047e2fb512f40b9b74b632774de3fa431611ecdc"),
    "bcl-mixed": ("996ddc296e07bcff598d7df858d714bdc088c4ca4fd6982acdf298e43c185218",
                  "31782f1b6aa2d65b9f721c0077dc465343e2277b04db5c71864fe3892cbd8626"),
    "bcl-signed": ("e31db595909a7cb5d4618576e6ef97ea1a97f25da9b8d2bf93013c50256a7a7e",
                   "4094b24c972d0c4d9bcf4cdddcd8fe8213e86c016926c7d55b9c608b782355e3"),
}
STATUS = "STATIC_POTENTIAL_ONLY"
CORE = "System.Private.CoreLib"
BUDGET = 50000


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        yield from csv.DictReader(stream)


def identity(row):
    return tuple(row[k] for k in ("assembly_identity", "type", "kind", "name", "signature"))


def reviewed_inputs(folder):
    # A shared candidate table does not identify a batch. Match the reviewed
    # declaration ledger and its summary before accepting the candidate bytes.
    evidence, summary = reviewed_snapshot(folder / "ledger.csv")
    phase = evidence.name
    require(phase in REVIEWED, "unsupported potential batch")
    summary_hash, sample_hash = REVIEWED[phase]
    sample = evidence / "candidate-instances.txt"
    require(digest(evidence / "summary.json") == digest(folder / "summary.json") == summary_hash
            and digest(sample) == sample_hash, "wrong " + phase + " batch")
    require((summary["target"], summary["patch"]) == ("win-x64", "10.0.14"), "wrong platform")
    for name in ("ledger.csv", "migration.csv"):
        require(digest(folder / name) == summary["hashes"][name], "wrong input " + name)
    return phase, summary, sample


class Source:
    def __init__(self, scan, shapes, folder):
        self.phase, summary, sample = reviewed_inputs(folder)
        table = folder / "migration.csv"
        self.saved = sample.read_text(encoding="utf-8").splitlines()
        self.inputs = {p.name: digest(p) for p in (folder / "summary.json", table, folder / "ledger.csv", sample)}
        self.inputs.update({"scan.jsonl": digest(scan), "instances.jsonl": digest(shapes)})
        self.declarations = list(rows(table))
        expected, self.owners = {}, defaultdict(set)
        for row in rows(folder / "ledger.csv"):
            if row["kind"] != "field":
                for token in row["tokens"].split():
                    self.owners[row["module"], token].add(row["task"])
            if row["candidate"] == "review_managed_body":
                key = identity(row)
                require(key not in expected, "duplicate candidate declaration")
                expected[key] = row
        require(len(expected) == len(self.declarations) == summary["counts"]["review_managed_body"],
                "candidate total mismatch")
        self.audit = Instances(scan, shapes)
        require(sum(self.audit.stats.values()) == 530824, "wrong call-site inventory")
        self.roots, self.included, self.excluded = [], [], []
        self.task_masks = defaultdict(int)
        self.first = {}
        for index, row in enumerate(self.declarations):
            raw = expected.pop(identity(row), None)
            require(raw and all(row[k] == v for k, v in raw.items()), "candidate/ledger identity mismatch")
            key = row["module"], row["tokens"]
            method = self.audit.graph.methods[key]
            require(method[4] == "IL" and not method[6] and row["load"] == "LOADED"
                    and "NATIVE" in row["observed"].split("+") and row["handler_ids"], "wrong seed")
            if self.audit.shapes[key][:2] != [0, 0]:
                self.excluded.append(index)
                continue
            root = (*key, (), ())
            self.first.setdefault(root, index)
            self.task_masks[row["task"]] |= 1 << len(self.roots)
            self.roots.append(root)
            self.included.append(index)
        require(not expected, "incomplete declaration set")
        self.full = (1 << len(self.roots)) - 1

    def build(self, budget):
        self.reach = p = Potential(self.roots, self.audit.expand, budget)
        self.ids = {node: i for i, node in enumerate(sorted(p.hits), 1)}
        self.methods = self.audit.graph.methods
        self.mvid = self.audit.graph.modules
        self.categories = defaultdict(list)
        for n in p.hits:
            method = self.methods[n[:2]]
            category = partition(method[4], method[6])
            if category:
                self.categories[category].append(n)
            require(list(map(len, n[2:])) == self.audit.shapes[n[:2]][:2]
                    and not any(PARAMETER.search(arg) for arg in n[2]+n[3]), "open reachable instance")
        self.boundaries = sorted((n for nodes in self.categories.values() for n in nodes),
                                 key=lambda n: (-p.hits[n].bit_count(), n))
        self.ranks = {node: rank for rank, node in enumerate(self.boundaries, 1)}
        self.stops = defaultdict(list)
        for node, _, reason, _ in p.stopped:
            self.stops[reason].append(node)
        self.check_reference()
        active = {n[:2] for n in p.hits}
        self.raw = {(source, offset): tuple(fields) for source, offset, *fields in self.audit.graph.calls
                    if source in active}
        require(all(self.raw[source[:2], pos][0] in ("call", "newobj") for source, pos, _ in p.sites),
                "non-direct opcode included")
        self.leaders = set(self.boundaries[:20])
        for group in list(self.categories.values()) + [
                [n for n in self.boundaries if n[2]], [n for n in self.boundaries if n[3]],
                [n for n in self.boundaries if n[2] and n[3]]]:
            if group:
                self.leaders.add(min(group, key=self.ranks.get))
        # The two IsNegative roots removed in the signed batch both reached these markers.
        expected = (7515, 7507) if self.phase == "bcl-signed" else (7517, 7509)
        for token, count in zip(("06000965", "060080FC"), expected, strict=True):
            node = CORE, token, (), ()
            require(p.hits[node].bit_count() == count, "reference reverse target mismatch")
            self.leaders.add(node)
        for node in sorted(self.leaders):
            p.check_reverse(node)

    def check_reference(self):
        p = self.reach
        top = ["Static sites only " + str(dict(sorted(self.audit.stats.items()))),
               f"Non-generic candidate declarations {len(self.roots)} unique static instances {len(p.hits)}",
               "Stopped sites by instance " + str({k: len(v) for k, v in self.stops.items()}),
               "Potential reach by service or intrinsic, not a missing-binding count"]
        for n in self.boundaries[:20]:
            top.append(f"{p.hits[n].bit_count()} {self.audit.describe(n)} {self.methods[n[:2]][5]}".rstrip())
        # Stop dict order depends on seed traversal. Compare its contents separately.
        prefix = "Stopped sites by instance "
        require(self.saved[2].startswith(prefix) and ast.literal_eval(self.saved[2][len(prefix):])
                == {k: len(v) for k, v in self.stops.items()}, "reference stopped-site counts differ")
        require(len(self.boundaries) == 4130 and self.saved[:2] == top[:2]
                and self.saved[3:] == top[3:], "frozen candidate inspection differs")

    def tasks(self, mask):
        return {task: (mask & subset).bit_count() for task, subset in self.task_masks.items() if mask & subset}

    def coverage(self, mask):
        tasks = self.tasks(mask)
        require(sum(tasks.values()) == mask.bit_count(), "task partition drift")
        return mask.bit_count(), self.reach.distinct(mask), compact(tasks)

    def key(self, n):
        module, token, types, methods = n
        return module, self.mvid[module], token, compact(types), compact(methods)

    def definition_tasks(self, n):
        return " ".join(sorted(self.owners.get(n[:2], ())))

    def path_id(self, n):
        hops = self.reach.chain(n)
        root = hops[0][0] if hops else n
        return self.first[root] + 1, len(hops)


    def focused(self, budget):
        # Sensitivity check only. A marker may have executable IL and a VM implementation
        # may stop there. Stop at any marker to distinguish long transitive dependencies.
        p = self.reach
        edges = defaultdict(list)
        self.direct_roots = defaultdict(int)
        for n, pos, t in p.sites:
            if n not in self.ranks:
                edges[n].append((pos, "direct", t))
            if n in p.aliases:
                self.direct_roots[t] |= p.aliases[n]
        near = self.front = Potential(self.roots, lambda node: edges.get(node, ()), budget)
        self.front_masks = {n: near.hits.get(n, 0) for n in self.boundaries}
        require(near.union(self.ranks.keys() & near.hits.keys()) == p.union(self.boundaries),
                "root union changed at first marker")
        for n, mask in self.front_masks.items():
            require(not (mask & ~p.hits[n]) and not (self.direct_roots[n] & ~mask), "frontier root mismatch")
        self.near_order = sorted(self.boundaries, key=lambda n: (-self.front_masks[n].bit_count(), n))
        self.near_rank = {n: i for i, n in enumerate(self.near_order, 1) if self.front_masks[n]}
        extra = set(self.near_order[:10])
        for nodes in self.categories.values():
            eligible = [n for n in nodes if n in self.near_rank]
            if eligible:
                extra.add(min(eligible, key=self.near_rank.get))
        for node in sorted(extra - self.leaders):
            p.check_reverse(node)
        self.leaders.update(extra)
        for node in sorted(self.leaders & self.near_rank.keys()):
            near.check_reverse(node)

    def signature(self, n):
        owner, name, sig, _, body, imported, attr, _, static = self.methods[n[:2]]
        return (*self.key(n), owner, name, sig, body, imported, int(attr), int(static), self.definition_tasks(n))

    def candidate_rows(self):
        for index, row in enumerate(self.declarations, 1):
            key = row["module"], row["tokens"]
            nt, nm = self.audit.shapes[key][:2]
            state = "OPEN_TYPE_AND_METHOD" if nt and nm else "OPEN_TYPE" if nt else "OPEN_METHOD" if nm else "SEED"
            yield (index, state, self.ids.get((*key, (), ()), ""), row["task"], row["scope"],
                   row["assembly_identity"], row["type"], row["kind"], row["name"], row["signature"],
                   key[0], self.mvid[key[0]], key[1], nt, nm, row["observed"], row["handler_ids"], row["witness"])

    def instance_rows(self):
        p = self.reach
        for node, ordinal in self.ids.items():
            parent = p.parent.get(node)
            path = self.path_id(node)
            yield (ordinal, *self.signature(node), self.ranks.get(node, ""), *self.coverage(p.hits[node]),
                   *path, self.ids[parent[0]] if parent else "", f"IL_{parent[1]:04X}" if parent else "")

    def rank_rows(self):
        for n in self.boundaries:
            method = self.methods[n[:2]]
            category = partition(method[4], method[6])
            first = self.front_masks[n]
            yield (self.ranks[n], self.ids[n], category, *self.signature(n), *self.coverage(self.reach.hits[n]),
                   self.direct_roots[n].bit_count(), first.bit_count(), self.near_rank.get(n, ""),
                   compact(self.tasks(first)), *self.path_id(n), int(n in self.leaders), "UNMEASURED")

    def group_rows(self):
        p = self.reach
        groups = [("marker", k, v) for k, v in sorted(self.categories.items())]
        groups.append(("marker_union", "ANY_MARKER", self.boundaries))
        groups.extend(("stop", k, v) for k, v in sorted(self.stops.items()))
        groups.append(("stop_union", "ANY_STOP", [n for n, *_ in p.stopped]))
        for family, label, items in groups:
            unique = set(items)
            first = ""
            if family.startswith("marker"):
                first = self.front.union(unique & self.front.hits.keys()).bit_count()
            yield (family, label, len(items), len(unique), len({n[:2] for n in unique}),
                   *self.coverage(p.union(unique)), first)

    def task_rows(self):
        p = self.reach
        candidates = Counter(r["task"] for r in self.declarations)
        markers = p.union(self.boundaries)
        stops = p.union(n for n, *_ in p.stopped)
        for task, count in sorted(candidates.items()):
            task_mask = self.task_masks.get(task, 0)
            closed = task_mask.bit_count()
            yield (task, count, closed, count - closed, (markers & task_mask).bit_count(),
                   (stops & task_mask).bit_count(), (markers & stops & task_mask).bit_count(),
                   (task_mask & ~(markers | stops)).bit_count())

    def stop_rows(self):
        for node, pos, reason, possible in sorted(self.reach.stopped):
            op, raw, spec, *ref = self.raw[node[:2], pos]
            possible_key = self.key(possible) if possible else ("",) * 5
            yield (self.ids[node], f"IL_{pos:04X}", op, raw, reason, spec, compact(ref), *possible_key,
                   self.definition_tasks(node), *self.coverage(self.reach.hits[node]), *self.path_id(node))

    def direct_rows(self):
        for node, pos, target in sorted(self.reach.sites):
            op, raw, spec, *_ = self.raw[node[:2], pos]
            yield self.ids[node], f"IL_{pos:04X}", op, raw, spec, self.ids[target]

    def chain_rows(self):
        for target in sorted(self.leaders, key=self.ranks.get):
            for view, graph in (("TRANSITIVE", self.reach), ("STOP_AT_FIRST_MARKER", self.front)):
                if target not in graph.hits:
                    continue
                path = graph.chain(target)
                require(path, "unexpected intrinsic root in managed-body candidates")
                index = self.first[path[0][0]]
                row = self.declarations[index]
                for step, (node, pos, end) in enumerate(path, 1):
                    op, raw, spec, *_ = self.raw[node[:2], pos]
                    yield (view, self.ranks[target], self.ids[target], graph.hits[target].bit_count(),
                           index + 1, row["task"], row["witness"].split(" | ")[0], len(path), step,
                           self.ids[node], self.audit.describe(node), f"IL_{pos:04X}", op, raw, spec,
                           self.ids[end], self.audit.describe(end))


KEY = "module mvid token type_arguments method_arguments"
METHOD = KEY + " type name open_signature body import intrinsic is_static definition_tasks"
ROOTS = "declarations root_instances declaration_tasks"
PATH = "sample_candidate shortest_hops"


def emit(directory, name, header, records):
    columns = header.split()
    require(len(columns) == len(set(columns)), "duplicate table column")
    file = directory / (name + ".csv")
    count = 0
    with file.open("x", encoding="utf-8", newline="") as stream:
        write = csv.writer(stream, lineterminator="\n").writerow
        write(["evidence", *columns])
        for record in records:
            require(len(columns) == len(record), f"wrong {name} row shape {len(record)} for {len(columns)}")
            write([STATUS, *record])
            count += 1
    return {"sha256": digest(file), "rows": count}


def publish(src, out, budget):
    tables = {
        "candidates": ("candidate state instance task scope assembly_identity type kind name signature module mvid "
                       "token type_arity method_arity previous_observed handler_ids previous_witness",
                       src.candidate_rows()),
        "instances": (f"instance {METHOD} marker_rank {ROOTS} {PATH} predecessor predecessor_site", src.instance_rows()),
        "markers": (f"rank instance category {METHOD} {ROOTS} direct_declarations first_marker_declarations "
                    f"first_marker_rank first_marker_tasks {PATH} reverse_checked measured_failure", src.rank_rows()),
        "groups": (f"family category occurrences instances methoddefs {ROOTS} first_marker_declarations",
                   src.group_rows()),
        "tasks": ("task candidates seeds open_candidates any_marker any_unexpanded_site both neither", src.task_rows()),
        "unexpanded": ("caller site opcode operand reason raw_method_spec raw_reference "
                       "possible_module possible_mvid possible_token possible_type_arguments possible_method_arguments "
                       f"caller_definition_tasks {ROOTS} {PATH}", src.stop_rows()),
        "direct": ("caller site opcode operand raw_method_spec target", src.direct_rows()),
        "shortest": ("view marker_rank marker_instance declarations candidate task previous_root_witness hops step "
                     "caller caller_display site opcode operand raw_method_spec target target_display", src.chain_rows()),
    }
    with tempfile.TemporaryDirectory(prefix="potential-", dir=out.parent) as temp:
        stage = Path(temp) / "results"
        stage.mkdir()
        hashes = {key + ".csv": emit(stage, key, header, data) for key, (header, data) in tables.items()}
        proof = dict(format=1, evidence=STATUS, phase=src.phase, target="win-x64", patch="10.0.14",
                     inputs=src.inputs, budget=budget, budget_exceeded=False, seeds=len(src.roots),
                     excluded_open_candidates=len(src.excluded), marker_union=src.reach.totals(src.boundaries)[0],
                     unexpanded_union=src.reach.totals(n for n, *_ in src.reach.stopped)[0],
                     checked_reverse=len(src.leaders), first_marker_reverse=len(src.leaders & src.near_rank.keys()),
                     reachable_first_markers=len(src.near_rank), actual_runtime_failures=None, tables=hashes)
        (stage / "manifest.json").write_text(json.dumps(proof, sort_keys=True, indent=2) + "\n",
                                             encoding="utf-8", newline="\n")
        stage.rename(out)
    print(f"{STATUS} candidates={len(src.declarations)} seeds={len(src.roots)} open={len(src.excluded)}")
    print(f"instances={len(src.ids)} direct={len(src.reach.sites)} unexpanded={len(src.reach.stopped)}")
    print(f"markers={len(src.boundaries)} union={proof['marker_union']} reverse={len(src.leaders)}")
    print("transitive count, first-marker count, reference")
    for node in list(dict.fromkeys(src.boundaries[:5] + src.near_order[:5])):
        print(src.reach.hits[node].bit_count(), src.front_masks[node].bit_count(), src.audit.describe(node))
    print("No measured failure count or missing binding classification.", out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scan", type=Path, required=True)
    parser.add_argument("--shapes", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    require(not args.out.exists() and args.out.parent.is_dir(), "expected a new output under an existing directory")
    evidence = Source(args.scan, args.shapes, args.report)
    evidence.build(BUDGET)
    evidence.focused(BUDGET)
    publish(evidence, args.out, BUDGET)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, csv.Error) as error:
        sys.exit(f"Static reach rejected. {error}")
