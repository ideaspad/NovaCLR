"""Join audited evidence with pinned declarations. Never infer execution from references."""
from collections import Counter, defaultdict
import csv
import hashlib
import json
import re

import baseline
from assign import ROOT, digest, require


def attribute(source, body):
    if source in ("AOT", "INTERPRETER"):
        require(body == "IL", "no original IL")
        return "ORIGINAL"
    if source == "BUILTIN":
        return "NATIVE"
    require(source in ("INDEX", "UNKNOWN"), "unknown source")
    return "UNKNOWN"


def observed_paths(body, builtin, stock):
    # A caller can dispatch to a C++ helper even when the identical MethodDef
    # runs on the interpreter when entered directly through the public ABI.
    routes = []
    if builtin:
        routes.append(attribute("BUILTIN", body))
    if stock:
        routes.append(attribute("INTERPRETER", body))
    return routes or ["UNKNOWN"]


def impacts(roots, edges, targets):
    # Condense cycles before propagating declaration bitsets through the DAG.
    # Iterative DFS keeps deeply nested framework graphs off the Python call stack.
    seen, order, reverse = set(), [], defaultdict(list)
    for node, children in edges.items():
        for child in children:
            reverse[child].append(node)
    for nodes in roots.values():
        for start in nodes:
            if start in seen:
                continue
            stack = [(start, False)]
            while stack:
                node, closing = stack.pop()
                if closing:
                    order.append(node)
                elif node not in seen:
                    seen.add(node)
                    stack.append((node, True))
                    stack.extend((child, False) for child in edges.get(node, ()))
    group = {}
    for start in reversed(order):
        stack = [start]
        while stack:
            node = stack.pop()
            if node in seen and node not in group:
                group[node] = start
                stack.extend(reverse.get(node, ()))
    dag = defaultdict(set)
    for node, parent in group.items():
        dag[parent].update(group[c] for c in edges.get(node, ()) if group[c] != parent)
    bits = defaultdict(int)
    for i, nodes in enumerate(roots.values()):
        for node in nodes:
            bits[group[node]] |= 1 << i
    results = Counter()
    wanted = defaultdict(list)
    for node in targets:
        if node in group:
            wanted[group[node]].append(node)
    for parent, children in dag.items():
        mask = bits.pop(parent, 0)
        for item in wanted[parent]:
            results[item] = mask.bit_count()
        for child in children:
            bits[child] |= mask
    return results


def verify_runtime(runtime):
    report = baseline.read_json(ROOT / "tests/compat/il/win-x64-10.0.14.json", baseline.IL_SHA256)
    corpus = hashlib.sha256()
    for file in sorted(runtime.glob("*.dll"), key=lambda p: p.name):
        corpus.update(file.name.encode() + b"\0" + bytes.fromhex(digest(file)))
    require(corpus.hexdigest() == report["corpusSha256"], "wrong implementation corpus or target")
    return report


TYPE = re.compile(r"\[([\w.]+)\]([\w.`+]+)")


class Graph:
    def __init__(self, scan):
        self.modules, self.forward, self.methods = {}, {}, {}
        self.defs, self.edges = defaultdict(list), defaultdict(list)
        self.calls = []
        with scan.open(encoding="utf-8") as stream:
            for line in stream:
                kind, *row = json.loads(line)
                if kind == "module":
                    assembly, mvid = row
                    require(assembly not in self.modules, "duplicate module")
                    self.modules[assembly] = mvid
                elif kind == "forward":
                    self.forward[tuple(row[:2])] = row[2]
                elif kind == "edge":
                    self.calls.append((node, *row))
                else:
                    owner, name, sig, target = row[:4]
                    if kind == "method":
                        node = (assembly, target)
                        self.methods[node] = row
                    self.defs[assembly, owner, kind, name, sig].append(target)
        require(len(self.methods) == 137880 and len(self.modules) == 172, "inventory drift")
        normalized = defaultdict(list)
        for (asm, owner, kind, name, sig), values in self.defs.items():
            normalized[asm, owner, kind, name, self.normalize(sig)].extend(values)
        self.defs = normalized

    def resolve(self, asm, name):
        seen = set()
        while (asm, name.split("+")[0]) in self.forward:
            require(asm not in seen, "type forward cycle")
            seen.add(asm)
            asm = self.forward[asm, name.split("+")[0]]
        return asm

    def normalize(self, signature):
        return TYPE.sub(lambda m: f"[{self.resolve(m[1], m[2])}]{m[2]}", signature)

    def find(self, asm, owner, kind, name, sig):
        asm = self.resolve(asm, owner)
        key = (asm, owner, "method" if kind == "constructor" else kind, name, self.normalize(sig))
        hits = self.defs.get(key, ())
        if len(hits) != 1:
            return []
        tokens = hits[0] if isinstance(hits[0], list) else hits
        return [(asm, t) for t in tokens]

    def link(self, out):
        # Only exact definition edges propagate. Closed arguments and ambiguous
        # TypeSpec/virtual sites stay visible without fabricating an instance.
        stats = Counter()
        with (out / "edges.csv").open("x", encoding="utf-8", newline="") as f:
            write = csv.writer(f).writerow
            write(["module", "caller", "il", "op", "token", "instantiation", "target", "resolution", "reference"])
            for node, il, op, raw, instance, *ref in self.calls:
                if len(ref) == 1:
                    hits = [(node[0], ref[0])] if ref[0] else []
                else:
                    match = TYPE.fullmatch(ref[0])
                    hits = self.find(match[1], match[2], "method", *ref[1:]) if match else []
                target = hits[0] if len(hits) == 1 else None
                if not target:
                    status = "unresolved"
                elif op not in ("call", "newobj"):
                    status = "dynamic_or_address"
                elif instance:
                    status = "generic_definition"
                else:
                    self.edges[node].append(target)
                    status = "direct"
                stats[status] += 1
                write([*node, il, op, raw, instance, ":".join(target or ()), status, " ".join(ref)])
        return dict(stats)

