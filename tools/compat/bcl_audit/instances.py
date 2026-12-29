"""Supplement the frozen v1 graph with static instance candidates, never execution evidence."""
import argparse
from collections import Counter, defaultdict, deque
import csv
import json
from pathlib import Path
import re
from paths import Graph, TYPE, ROOT, digest, require, impacts
from report import INPUTS
from frozen import snapshot

PARAMETER = re.compile(r"(!{1,2})([0-9]+)")
GENERIC = re.compile(r"(?:class|valuetype) (\[[\w.]+\][\w.`+]+)<(.+)>")
SHAPES = "8449ae2d8a099a8f3ed7d34b1a058b89b3ba3f5843b59314385498b6e9d632e5"


def arguments(text):
    if not text:
        return ()
    if "fnptr " in text or "<>" in text:
        return None
    pairs = {"<": ">", "(": ")", "[": "]"}
    stack, values, start = [], [], 0
    for i, char in enumerate(text):
        if char in pairs:
            stack.append(pairs[char])
        elif char in ">)]":
            if not stack or stack.pop() != char:
                return None
        elif char == "," and not stack:
            values.append(text[start:i])
            start = i + 1
    values.append(text[start:])
    return None if stack or not all(values) else tuple(values)


def close(values, types, methods):
    def substitute(match):
        params = types if match[1] == "!" else methods
        index = int(match[2])
        return params[index] if index < len(params) else match[0]

    result = tuple(PARAMETER.sub(substitute, arg) for arg in values)
    if any(PARAMETER.search(arg) or len(arg) > 4096 for arg in result):
        return None
    return result


def classify(op, interface, virtual):
    if op not in ("call", "newobj"):
        return "dynamic_or_address"
    if interface and virtual:
        return "interface"
    return "direct"


def walk(root, expand, budget):
    yield from walk_many([root], expand, budget)


def walk_many(roots, expand, budget):
    queue = deque(dict.fromkeys(roots))
    seen = set(queue)
    require(len(seen) <= budget, "instance budget exceeded, incomplete graph")
    while queue:
        node = queue.popleft()
        yield node
        for _, status, target in expand(node):
            if status == "direct" and target not in seen:
                require(len(seen) < budget, "instance budget exceeded, incomplete graph")
                seen.add(target)
                queue.append(target)


class Instances:
    def __init__(self, scan, shapes):
        require(digest(scan) == INPUTS["scan.jsonl"] and digest(shapes) == SHAPES, "wrong audit input")
        self.graph = Graph(scan)
        self.shapes = {}
        with shapes.open(encoding="utf-8") as stream:
            for line in stream:
                module, token, *flags = json.loads(line)
                self.shapes[module, token] = flags
        require(self.shapes.keys() == self.graph.methods.keys(), "method set drift")
        self.sites = defaultdict(list)
        self.stats = Counter()
        for caller, pos, op, raw, spec, *ref in self.graph.calls:
            edge = self.resolve(caller, op, spec, ref)
            self.sites[caller].append((pos, *edge))
            status, target = edge
            if target is not None and (target[2] or target[3]):
                status += "_open" if any(PARAMETER.search(x) for x in target[2] + target[3]) else "_closed"
            self.stats[status] += 1

    def resolve(self, caller, op, spec, ref):
        types = ()
        if len(ref) == 1:
            if not ref[0]:
                return "indirect", None
            target = caller[0], ref[0]
            if self.shapes[target][0]:
                if self.graph.methods[target][0] != self.graph.methods[caller][0]:
                    return "unknown_owner", None
                types = tuple("!" + str(i) for i in range(self.shapes[target][0]))
        else:
            generic = GENERIC.fullmatch(ref[0])
            owner = TYPE.fullmatch(generic[1] if generic else ref[0])
            if not owner:
                return "unknown_owner", None
            hits = self.graph.find(owner[1], owner[2], "method", *ref[1:])
            if len(hits) != 1:
                return "unknown_member", None
            target = hits[0]
            if generic:
                types = arguments(self.graph.normalize(generic[2]))
        methods = arguments(self.graph.normalize(spec))
        nt, nm, interface, virtual = self.shapes[target]
        if types is None or methods is None or (len(types), len(methods)) != (nt, nm):
            return "unknown_arguments", None
        return classify(op, interface, virtual), (*target, types, methods)

    def expand(self, node):
        for pos, status, target in self.sites.get(node[:2], ()):
            if target is None:
                yield pos, status, None
                continue
            types, methods = (close(args, *node[2:]) for args in target[2:])
            if types is None or methods is None:
                yield pos, "unknown_arguments", None
                continue
            yield pos, status, (*target[:2], types, methods)

    def describe(self, node):
        if not node:
            return "?"
        owner, name, _, _, body, _, intrinsic, *_ = self.graph.methods[node[:2]]

        def fmt(args):
            return "<" + ",".join(args) + ">" if args else ""

        return (f"{node[0]}:{node[1]} {owner}{fmt(node[2])}::{name}{fmt(node[3])} "
                f"{body}" + (" Intrinsic" if intrinsic else ""))

    def candidates(self, table, budget):
        snapshot(table)
        roots, edges, boundary = {}, {}, set()
        with table.open(encoding="utf-8", newline="") as stream:
            for i, row in enumerate(csv.DictReader(stream)):
                key = row["module"], row["tokens"]
                if self.shapes[key][:2] == [0, 0]:
                    roots[i] = [(*key, (), ())]
        seeds = [nodes[0] for nodes in roots.values()]
        stops = Counter()
        for node in walk_many(seeds, self.expand, budget):
            method = self.graph.methods[node[:2]]
            if method[4] != "IL" or method[6]:
                boundary.add(node)
            edges[node] = []
            for _, status, target in self.expand(node):
                if status == "direct":
                    edges[node].append(target)
                else:
                    stops[status] += 1
        reach = impacts(roots, edges, boundary)
        print("Non-generic candidate declarations", len(roots), "unique static instances", len(edges))
        print("Stopped sites by instance", dict(stops))
        print("Potential reach by service or intrinsic, not a missing-binding count")
        for node in sorted(boundary, key=lambda n: (-reach[n], n)):
            print(f"{reach[node]} {self.describe(node)} {self.graph.methods[node[:2]][5]}".rstrip())

    def inspect(self, root, budget, depth):
        require(root[:2] in self.shapes and list(map(len, root[2:])) == self.shapes[root[:2]][:2],
                "wrong root identity or arity")
        require(not any(PARAMETER.search(arg) for arg in root[2] + root[3]), "open root")
        totals, bodies = Counter(), Counter()
        distance = {root: 0}
        lines = []
        for node in walk(root, self.expand, budget):
            body = self.graph.methods[node[:2]][4]
            bodies[body] += 1
            for pos, status, target in self.expand(node):
                totals[status] += 1
                if status == "direct":
                    distance.setdefault(target, distance[node] + 1)
                if distance[node] < depth:
                    lines.append(f"{self.describe(node)} IL_{pos:04X} {status} -> {self.describe(target)}")
        print("Root", self.describe(root))
        print("Unique static instances", sum(bodies.values()), dict(bodies))
        print("Call sites by instance", dict(totals))
        for line in lines:
            print(line)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scan", type=Path)
    parser.add_argument("shapes", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--root", help="Module:MethodDef, e.g. System.Linq:0600010D")
    mode.add_argument("--candidates", type=Path, help="frozen migration.csv")
    parser.add_argument("--type", action="append", default=[])
    parser.add_argument("--method", action="append", default=[])
    parser.add_argument("--depth", type=int, default=2)
    parser.add_argument("--budget", type=int, default=50000)
    args = parser.parse_args()
    audit = Instances(args.scan, args.shapes)
    print("Static sites only", dict(sorted(audit.stats.items())))
    if args.root:
        module, token = args.root.split(":")
        audit.inspect((module, token, tuple(args.type), tuple(args.method)), args.budget, args.depth)
    if args.candidates:
        audit.candidates(args.candidates, args.budget)
