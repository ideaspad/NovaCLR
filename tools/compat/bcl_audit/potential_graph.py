"""Closed-instance root unions, cycle-safe propagation and independent reverse distances."""
from collections import defaultdict, deque
import json

from impact import reverse_paths
from instances import walk_many
from paths import impacts


STOPS = {"dynamic_or_address", "indirect", "interface", "unknown_arguments", "unknown_member", "unknown_owner"}


def require(test, reason):
    if not test:
        raise ValueError(reason)


def compact(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"), sort_keys=True)


def encoded(node):
    # Avoid collisions among different instantiations when adapting impact.reverse_paths.
    return node[0] + ":" + compact(node[1:])


def partition(body, intrinsic):
    # Body is the primary partition. Intrinsic remains an independent annotation.
    return ("IL_Intrinsic" if intrinsic else "") if body == "IL" else body


class Potential:
    """Bit i corresponds to a declaration. Alias counts use the first bit for each distinct root."""
    def __init__(self, roots, expand, budget):
        self.roots = roots
        self.aliases = defaultdict(int)
        self.representatives = 0
        for i, root in enumerate(roots):
            if root not in self.aliases:
                self.representatives |= 1 << i
            self.aliases[root] |= 1 << i
        self.sites, self.stopped = [], []
        self.parent = {}
        self.hits = {}
        edges = defaultdict(list)

        def ordered(node):
            sites = sorted(expand(node), key=lambda s: s[0])
            require(len({s[0] for s in sites}) == len(sites), "duplicate instance call site")
            for pos, status, target in sites:
                if status == "direct":
                    require(target is not None, "missing direct target")
                    edges[node].append(target)
                    self.sites.append((node, pos, target))
                    if target not in self.aliases:
                        self.parent.setdefault(target, (node, pos))
                else:
                    require(status in STOPS, f"unknown stop {status}")
                    self.stopped.append((node, pos, status, target))
            return sites

        for node in walk_many(sorted(self.aliases), ordered, budget):
            self.hits[node] = self.aliases.get(node, 0)
        require(set(self.hits) == self.aliases.keys() | self.parent.keys(), "unreachable instance or invalid parent")
        # Fixed point over the complete reachable graph. Duplicate sites and cycles cannot
        # increase a root count. Cross-check all counts with the existing SCC algorithm.
        queue = deque(sorted(self.aliases))
        pending = set(queue)
        while queue:
            node = queue.popleft()
            pending.remove(node)
            mask = self.hits[node]
            for target in edges[node]:
                if mask & ~self.hits[target]:
                    self.hits[target] |= mask
                    if target not in pending:
                        pending.add(target)
                        queue.append(target)
        counts = impacts({i: [r] for i, r in enumerate(roots)}, edges, self.hits)
        require(all(m and m.bit_count() == counts[n] for n, m in self.hits.items()),
                "static root propagation differs from SCC counts")
        # impact.reverse_paths uses opaque module:caller strings. Serialize both argument
        # vectors as part of caller, preserving the closed key at every reverse hop.
        self.keys = {n: encoded(n) for n in self.hits}
        require(len(set(self.keys.values())) == len(self.keys), "ambiguous closed method projection")
        self.reverse_input = [
            dict(module=n[0], caller=self.keys[n].split(":", 1)[1], il=pos, target=self.keys[t],
                 resolution="direct") for n, pos, t in self.sites
        ]

    def union(self, nodes):
        result = 0
        for n in nodes:
            result |= self.hits[n]
        return result

    def distinct(self, mask):
        return (mask & self.representatives).bit_count()

    def totals(self, nodes):
        mask = self.union(nodes)
        return mask.bit_count(), self.distinct(mask)

    def chain(self, target):
        chain = []
        while target in self.parent:
            node, offset = self.parent[target]
            chain.append((node, offset, target))
            target = node
        require(target in self.aliases, "missing path root")
        return list(reversed(chain))

    def check_reverse(self, target):
        via = reverse_paths(self.reverse_input, [self.keys[target]])
        mask = 0
        shortest = None
        for root, aliases in self.aliases.items():
            key = self.keys[root]
            if key in via:
                mask |= aliases
                length = via[key][0]
                shortest = length if shortest is None else min(length, shortest)
        chain = self.chain(target)
        require(mask == self.hits[target] and shortest == len(chain),
                f"reverse coverage or shortest distance mismatch {self.keys[target]}")
        for i, (source, _, end) in enumerate(chain):
            require(via[self.keys[source]][0] == shortest - i == via[self.keys[end]][0] + 1,
                    "non-shortest representative hop")
