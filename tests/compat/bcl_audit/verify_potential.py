"""Verify the normalized tables on their own and write a small static review sheet.

Usage with Python 3.11+ from the root: python -B tests/compat/bcl_audit/verify_potential.py REPORT [--sheet NEW]
Exit 0 after validation, 1 on drift/data failure, 2 for invalid arguments.
The verifier reconstructs selected root sets and shortest distances from direct.csv.
It never reads the PE, invokes a host or re-expands the .NET instances.
"""
import argparse
from collections import Counter, defaultdict, deque
import csv
import hashlib
import json
from pathlib import Path
import io
import sys


PREVIOUS_SHEET = "d81404678c7647842ccf16a005b73650bd423273d2dd3880dd1d44699aedc0cd"
BATCHES = {
    "bcl-scale": dict(manifest="6b7c7fd4cea2df8bba852c0e8d7cc4fe91514f28449a66f12fbcb2ad6a5a56bd",
                      summary="e2ee7a88cf677b25a322bd2c3785e37edc0e339974b1141946e978e8c61ca805",
                      candidates=13214, seeds=10883, both=7575, neither=2443, sheet=PREVIOUS_SHEET),
    "bcl-mixed": dict(manifest="6ef54e1c60ad6313ed066c6c63d91695c2964d414ad7a7dc5ece24e78b323ce0",
                      summary="996ddc296e07bcff598d7df858d714bdc088c4ca4fd6982acdf298e43c185218",
                      candidates=13211, seeds=10880, both=7575, neither=2440, sheet=PREVIOUS_SHEET),
    "bcl-signed": dict(manifest="7dd011a3c61102016c9f255dc2bccfd94d3bf4ca4170714e2978b270f8cd464c",
                       summary="e31db595909a7cb5d4618576e6ef97ea1a97f25da9b8d2bf93013c50256a7a7e",
                       candidates=13209, seeds=10878, both=7573, neither=2440,
                       sheet="4f62de3f431fab92388ccc96e21bdcf6de61ba9d2ee6eae96934332e0742c654"),
}


def require(test, reason):
    if not test:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def verify(folder):
    payload = (folder / "manifest.json").read_bytes()
    manifest = json.loads(payload)
    status = "STATIC_POTENTIAL_ONLY"
    require(manifest["format"] == 1 and manifest["evidence"] == status
            and isinstance(manifest["phase"], str) and manifest["phase"] in BATCHES
            and manifest["actual_runtime_failures"] is None and not manifest["budget_exceeded"], "wrong evidence")
    batch = BATCHES[manifest["phase"]]
    require(hashlib.sha256(payload).hexdigest() == batch["manifest"], manifest["phase"] + " manifest digest drift")
    require(manifest["inputs"]["summary.json"] == batch["summary"], "wrong input")

    def read(name):
        file = folder / (name + ".csv")
        expected = manifest["tables"][file.name]
        require(digest(file) == expected["sha256"], f"digest drift {name}")
        n = 0
        with file.open(encoding="utf-8", newline="") as stream:
            for r in csv.DictReader(stream):
                require(r["evidence"] == status and None not in r.values() and None not in r, f"invalid row {name}")
                n += 1
                yield r
        require(n == expected["rows"], f"size drift {name}")

    nodes = {r["instance"]: r for r in read("instances")}
    candidates = {r["candidate"]: r for r in read("candidates")}
    markers = {r["instance"]: r for r in read("markers")}
    keys = ("module", "mvid", "token", "type_arguments", "method_arguments")
    require(len(set(tuple(r[k] for k in keys) for r in nodes.values())) == len(nodes) == 31513,
            "duplicate closed instance")
    require(len(candidates) == batch["candidates"] and len(markers) == 4130, "wrong candidate table")
    tasks = {r["task"]: r for r in read("tasks")}
    declared = Counter(r["task"] for r in candidates.values())
    raw = defaultdict(list)
    for index, r in candidates.items():
        if r["state"] == "SEED":
            seed = nodes[r["instance"]]
            require(all(r[k] == seed[k] for k in keys[:3]) and seed["type_arguments"] ==
                    seed["method_arguments"] == "[]" and r["type_arity"] == r["method_arity"] == "0", "bad seed")
            raw[r["instance"]].append(index)
        else:
            require(r["state"].startswith("OPEN_") and not r["instance"]
                    and int(r["type_arity"]) + int(r["method_arity"]) > 0, "unjustified open root")
    require(len(raw) == manifest["seeds"] == batch["seeds"], "root drift")
    require(all(r["measured_failure"] == "UNMEASURED" for r in markers.values()), "unfounded failure")
    parents, first_parents = defaultdict(set), defaultdict(set)
    edges = {}
    for r in read("direct"):
        src, dst = r["caller"], r["target"]
        require(src in nodes and dst in nodes and r["opcode"] in ("call", "newobj"), "unexpected edge")
        require((src, r["site"]) not in edges, "duplicate edge")
        edges[src, r["site"]] = (dst, r["opcode"], r["operand"])
        parents[dst].add(src)
        if src not in markers:
            first_parents[dst].add(src)
    require(len(edges) == 122873, "direct-site total drift")
    seen = set()
    stops = defaultdict(list)
    for r in read("unexpanded"):
        key = r["caller"], r["site"]
        require(key not in edges and key not in seen and key[0] in nodes, "unexpanded site was followed")
        seen.add(key)
        stops[r["reason"]].append(key[0])
        source = nodes[key[0]]
        require(all(source[k] == r[k] for k in ("declarations", "root_instances", "declaration_tasks")),
                "stop attribution drift")
    require(len(seen) == 30749, "unexpanded-site total drift")
    for instance, row in nodes.items():
        parent = row["predecessor"]
        if parent:
            require(edges[parent, row["predecessor_site"]][0] == instance and
                    int(nodes[parent]["shortest_hops"]) + 1 == int(row["shortest_hops"]) and
                    row["sample_candidate"] == nodes[parent]["sample_candidate"], "invalid predecessor path")
        else:
            require(row["sample_candidate"] in raw[instance] and row["shortest_hops"] == "0", "unknown origin")
    for (src, _), (dst, *_) in edges.items():
        require(int(nodes[dst]["shortest_hops"]) <= int(nodes[src]["shortest_hops"]) + 1,
                "shorter path omitted")
    def reverse(group, adjacency):
        dist = {t: 0 for t in group}
        queue = deque(dist)
        roots = {}
        while queue:
            node = queue.popleft()
            if node in raw:
                for i in raw[node]:
                    roots[i] = dist[node]
            for parent in adjacency.get(node, ()):
                if parent not in dist:
                    dist[parent] = dist[node]+1
                    queue.append(parent)
        return roots

    def by_task(indices):
        return dict(Counter(candidates[i]["task"] for i in indices))

    cats = defaultdict(list)
    for i, row in markers.items():
        cats[row["category"]].append(i)
        require(all(row[k] == nodes[i][k] for k in (*keys, "declarations", "declaration_tasks",
                                                     "shortest_hops", "sample_candidate")), "marker identity")
        direct = sum(len(raw[c]) for c in parents[i] if c in raw)
        require(direct == int(row["direct_declarations"]) <= int(row["first_marker_declarations"])
                <= int(row["declarations"]), "wrong direct count or inclusion")
    unions = {}
    for r in read("groups"):
        family, name = r["family"], r["category"]
        group = cats if family.startswith("marker") else stops
        scope = [n for items in group.values() for n in items] if family.endswith("union") else group[name]
        hits = reverse(scope, parents)
        require(len(hits) == int(r["declarations"]) == int(r["root_instances"])
                and len(scope) == int(r["occurrences"]) and len(set(scope)) == int(r["instances"])
                and by_task(hits) == json.loads(r["declaration_tasks"]), "group drift " + name)
        if family.startswith("marker"):
            require(len(reverse(scope, first_parents)) == int(r["first_marker_declarations"]), "first-marker drift")
        if family.endswith("union"):
            unions[family] = set(hits)
    marker, stopped = unions["marker_union"], unions["stop_union"]
    require(len(marker) == manifest["marker_union"] and len(stopped) == manifest["unexpanded_union"], "union drift")
    for task, row in tasks.items():
        roots = {i for idx in raw.values() for i in idx if candidates[i]["task"] == task}
        vals = [declared[task], len(roots), declared[task]-len(roots), len(roots & marker), len(roots & stopped),
                len(roots & marker & stopped), len(roots - marker - stopped)]
        require(vals == [int(row[k]) for k in ("candidates", "seeds", "open_candidates", "any_marker",
                "any_unexpanded_site", "both", "neither")], "task coverage drift " + task)
    chains = defaultdict(list)
    for r in read("shortest"):
        chains[r["marker_instance"], r["view"]].append(r)
    selected = {i for i, r in markers.items() if r["reverse_checked"] == "1"}
    require(len(selected) == manifest["checked_reverse"], "reverse scope")
    direct = sorted(markers, key=lambda i: (-int(markers[i]["direct_declarations"]), int(i)))
    selected.update(direct[:12])
    records = []
    for target in sorted(selected, key=lambda i: int(markers[i]["rank"])):
        row = markers[target]
        for view, adjacency, k, tasks_key in [
                ("TRANSITIVE", parents, "declarations", "declaration_tasks"),
                ("STOP_AT_FIRST_MARKER", first_parents, "first_marker_declarations", "first_marker_tasks")]:
            hits = reverse([target], adjacency)
            require(len(hits) == int(row[k]) and by_task(hits) == json.loads(row[tasks_key]), "incorrect selected rank")
            if row["reverse_checked"] == "1" and hits:
                path = chains.pop((target, view))
                root = path[0]["candidate"]
                require(len(path) == min(hits.values()) == hits[root], "chain not shortest")
                caller = candidates[root]["instance"]
                for step, hop in enumerate(path, 1):
                    require(caller == hop["caller"] and step == int(hop["step"]) and
                            edges[caller, hop["site"]] == (hop["target"], hop["opcode"], hop["operand"])
                            and (view == "TRANSITIVE" or caller not in markers), "incorrect hop")
                    caller = hop["target"]
                require(caller == target, "incorrect path endpoint")
        n, witness = target, []
        while nodes[n]["predecessor"]:
            child = nodes[n]
            n = child["predecessor"]
            witness.append(f"{nodes[n]['module']}:{nodes[n]['token']}@{child['predecessor_site']}")
        require(len(witness) == int(row["shortest_hops"]), "representative hop count")
        source = candidates[row["sample_candidate"]]
        records.append([status, row["rank"], *[row[k] for k in keys], row["type"], row["name"],
                        row["open_signature"], row["category"], row["definition_tasks"], row["direct_declarations"],
                        row["first_marker_declarations"], row["declarations"], source["task"],
                        source["previous_witness"].split(" | ")[0],
                        " > ".join(reversed(witness)), "UNMEASURED"])
    require(not chains, "unexpected extra path")
    require(len(records) == 32 and len(marker & stopped) == batch["both"] and
            manifest["seeds"] - len(marker | stopped) == batch["neither"], "root intersection or selection drift")
    require(hashlib.sha256(sheet_bytes(records)).hexdigest() == batch["sheet"], "candidate sheet digest drift")
    return records


def sheet_bytes(records):
    stream = io.StringIO(newline="")
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow(("evidence rank module mvid token type_arguments method_arguments type name signature "
                     "category definition_tasks direct_declarations first_marker_declarations declarations "
                     "example_task previous_root_witness shortest_callers measured_failure").split())
    writer.writerows(records)
    return stream.getvalue().encode("utf-8")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("folder", type=Path)
    ap.add_argument("--sheet", type=Path, help="new summary CSV, opened exclusively")
    options = ap.parse_args()
    records = verify(options.folder)
    data = sheet_bytes(records)
    if options.sheet:
        with options.sheet.open("xb") as output:
            output.write(data)
    print("PASS static tables, closed identities, all shortest predecessors, direct counts and task unions")
    print("PASS reverse sets for", len(records), "selected instances. Runtime failure status remains unmeasured.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, csv.Error) as error:
        sys.exit(f"Static table verification failed. {error}")
