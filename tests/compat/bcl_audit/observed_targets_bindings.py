"""Join executed calls to pinned Priority and framework metadata by physical site."""
from collections import defaultdict
from functools import lru_cache
import json

from observed_targets_metadata import CORE, CORE_SHA, VB, VB_SHA, check_scans, require, signed
from instances import GENERIC, Instances, close
from paths import TYPE
from scale_meta import MVID


PRIORITY = "Priority"
MODULES = {signed.IMAGE: PRIORITY, CORE_SHA: CORE, VB_SHA: VB}
IDENTITIES = {
    PRIORITY: "2c107853-8ca9-4270-b221-f8cc0581189c",
    CORE: MVID,
    VB: "fa288719-495b-40a1-b275-2142817f3d39",
}
OPS = {"call": "28", "callvirt": "6F", "newobj": "73"}


def declaration_map(graph, table):
    """Check the whole declaration ledger and return one owner per accessor."""
    result = {}
    for i, row in enumerate(table):
        assembly = row["assembly_identity"].split(",")[0]
        owner, kind, member, signature = (row[k] for k in ("type", "kind", "name", "signature"))
        nodes = graph.find(assembly, owner, kind, member, signature)
        declared = [(row["module"], token) for token in row["tokens"].split()]
        require(row["module"] == graph.resolve(assembly, owner) and nodes == declared,
                f"wrong declaration binding {i + 2}: {owner}::{member}")
        if kind == "field":
            continue
        for node in nodes:
            require(node not in result and node in graph.methods, f"ambiguous MethodDef {node}")
            result[node] = i
    return result


class Bindings:
    def __init__(self, metadata):
        check_scans(metadata)
        self.instances = Instances(metadata / "scan.jsonl", metadata / "shapes.jsonl")
        self.graph = self.instances.graph
        self.calls = {}
        self.callers = {}
        self.names = defaultdict(set)
        for module in (CORE, VB):
            require(self.graph.modules.get(module) == IDENTITIES[module], f"wrong MVID for {module}")
        for node, offset, op, raw, spec, *ref in self.graph.calls:
            if node[0] in (CORE, VB) and op in OPS:
                self.add(node, offset, op, raw, spec, ref)
        with (metadata / "caller.jsonl").open(encoding="utf8") as stream:
            header = json.loads(next(stream))
            require(header == ["module", PRIORITY, IDENTITIES[PRIORITY]], "wrong Priority MVID")
            for line in stream:
                kind, *fields = json.loads(line)
                if kind == "method":
                    caller = PRIORITY, fields[3]
                    self.callers[caller] = "::".join(fields[:2])
                elif kind == "edge":
                    offset, op, raw, spec, *ref = fields
                    if op in OPS and len(ref) == 3:
                        self.add(caller, offset, op, raw, spec, ref)
                        self.names[ref[1]].add((caller, f"IL_{offset:04X}"))

    def add(self, caller, offset, op, raw, spec, ref):
        key = caller, f"IL_{offset:04X}"
        require(key not in self.calls, f"duplicate metadata site {key}")
        self.calls[key] = op, raw, spec, ref

    @lru_cache(maxsize=65536)
    def resolve(self, caller, site, operand, type_args, method_args):
        edge = self.calls.get((caller, site))
        require(edge and edge[1] == operand, f"IL operand mismatch at {caller} {site} {operand}")
        op, _, spec, ref = edge
        status, target = self.instances.resolve(caller, op, spec, ref)
        # A virtual instruction alone is not evidence of a concrete target.
        # Only accept its exact resolved definition together with the executed frame.
        require(target and (status == "direct" or op == "callvirt"),
                f"unresolved IL call at {caller} {site}: {status}")
        types, methods = (close(args, type_args, method_args) for args in target[2:])
        require(types is not None and methods is not None, f"open IL call at {caller} {site}")
        return target[0], target[1], types, methods

    def checked(self, row, parent=None, service=False):
        _, source, caller, site, operand, dest, token, name = row
        require(source in MODULES and dest in (CORE_SHA, VB_SHA), "unreviewed managed image")
        node = MODULES[dest], token
        method = self.graph.methods.get(node)
        require(method and token == method[3] and name == "::".join(method[:2]),
                f"wrong managed definition {node} {name}")
        require(service or (method[4] == "IL" and method[7] > 0), f"missing IL body {node}")
        owner = MODULES[source], caller
        if parent is None:
            require(source == signed.IMAGE, f"non-Priority root at {site}")
            parent = (*owner, (), ())
        require(owner == parent[:2], "wrong parent module or token")
        actual = self.resolve(owner, site, operand, *parent[2:])
        require(actual[:2] == node, f"wrong target at {owner} {site}: {node} vs {actual}")
        return actual

    def native_sites(self, nodes):
        """Resolve sibling overloads as well. The native handler alone is ambiguous."""
        family = {(node[0], *self.graph.methods[node][:2]) for node in nodes}
        result = {}
        for module, owner, name in family:
            for caller, site in self.names[name]:
                op, raw, _, ref = self.calls[caller, site]
                generic = GENERIC.fullmatch(ref[0])
                declared = TYPE.fullmatch(generic[1] if generic else ref[0])
                if not declared or declared[2] != owner or self.graph.resolve(declared[1], owner) != module:
                    continue
                target = self.resolve(caller, site, raw, (), ())
                if target[0] == module and tuple(self.graph.methods[target[:2]][:2]) == (owner, name):
                    result[caller[1], site, OPS[op], raw] = target
        return result
