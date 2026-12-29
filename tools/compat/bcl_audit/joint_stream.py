"""Match additive typed trees to native-to-IL dispatch changes in two Priority captures.

Use the normal managed stack parser. An unchanged root must retain every original
row in order. Historical scalar returns, handlers, services and throws are kept
separate. Decline unreviewed callback/reordering shapes instead of guessing.
"""
from collections import Counter
from dataclasses import dataclass
from functools import lru_cache
from itertools import zip_longest
import re

from joint_pe import check
from linked_events import LinkedFrame, parse_events

OUTCOME = {"20000": "return", "20001": "unwind"}
NATIVE = re.compile("1[0-9A-F]{4}")
OPS = {"28", "6F", "73"}
EVENTS = {"enter", "return", "unwind", "throw", "rethrow", "service"}


@dataclass(frozen=True)
class Dispatch:
    number: int
    visit: tuple
    older: tuple
    newer: tuple

    @property
    def added(self):
        return self.older != self.newer


def fields(raw, width):
    parts = tuple(raw.rstrip(b"\n\r").decode("utf8").split("\t"))
    check(len(parts) == width and all(parts), "malformed dispatch data")
    return parts


def actual_visit(image, visit, route):
    """A constrained call is observed both at the prefix and at the following opcode."""
    caller, label, opcode, operand, entry, method = visit
    check(opcode in OPS and (entry, method) == route[4:], "wrong dispatch owner")
    check(image.method(method).full_name == caller, "wrong caller name")
    il, _ = image.site(method, route[1], operand)
    prefix = 6 if il.startswith("fe16") else 0
    check(int(label[3:], 16) == int(route[1][3:], 16) + prefix and
          label == f"IL_{int(label[3:], 16):04X}" and il[2 * prefix:2 * prefix + 2].upper() == opcode,
          "wrong physical call or constrained prefix")


class Replay:
    def __init__(self, app, images, *, virtual_calls=(), implicit_faults=()):
        self.app = app
        self.images = images
        self.virtual_calls = frozenset(virtual_calls)
        self.implicit_faults = frozenset(implicit_faults)
        self.counts = Counter(added_roots=0, added_rows=0)
        self.calls = Counter()
        self.edges = Counter()
        self.renumbered = Counter()
        self.sites = Counter()
        self.delegates = Counter()
        self._visit = lru_cache(maxsize=8192)(self._checked_visit)
        self._edge = lru_cache(maxsize=8192)(self._checked_edge)

    def _checked_visit(self, visit, route):
        actual_visit(self.app, visit, route)

    def _checked_edge(self, source, caller, site, operand, dest, token, name, event, added):
        check(source in self.images and dest in self.images, "unrecognized image")
        target = self.images[dest].method(token)
        check(target.full_name == name, "wrong MethodDef name")
        check(event == "service" or target.ordinary_il(), "managed entry without a real IL body")
        if event in ("throw", "rethrow"):
            check(int(site[3:], 16) < len(target.code), "fault outside method")
            return ""
        code, (ref_name, _, _) = self.images[source].site(caller, site, operand)
        if added and event == "enter" and not operand.startswith("06"):
            check(target.name == ref_name or target.name.endswith("." + ref_name),
                  "mismatched physical method name")
        return code

    def routes(self, before, after):
        previous = None
        for number, (old, new) in enumerate(zip_longest(before, after), 1):
            check(old and new, "dispatch streams differ in length")
            self.counts["audit_rows"] += 1
            if old == new and b"\t2000" not in new and b"\t1000A\t" not in new:
                previous = new
                continue
            current = fields(new, 6)
            code = current[2]
            if old == new and code not in OUTCOME and code != "1000A":
                previous = new
                continue
            prior = current if old == new else fields(old, 6)
            check(previous, f"orphan dispatch at {number}")
            visit = fields(previous, 6)
            check(prior[1] == current[1] and prior[4:] == current[4:], f"dispatch moved at {number}")
            self._visit(visit, current)
            if prior != current:
                check(NATIVE.fullmatch(prior[2]) and prior[0] == visit[0],
                      f"not a prior native call at {number}")
            if code in OUTCOME:
                check(prior[2] != "1000A", f"unreviewed delegate dispatch at {number}")
                yield Dispatch(number, visit, prior, current)
            else:
                check(NATIVE.fullmatch(code) and prior[:3] == current[:3] and current[0] == visit[0],
                      f"unexpected non-IL change at {number}")
                if prior != current:
                    self.renumbered[(*visit, prior[1], code, prior[3], current[3])] += 1
                if code == "1000A":
                    self.delegates[visit] += 1
            previous = new

    def parsed(self, stream):
        # Buffer only the current call tree. The parser verifies the full
        # eight-column key on exits, parent method, image and exception nesting.
        pending = []

        def records():
            for raw in stream:
                row = raw.rstrip(b"\r\n").decode("utf8").split("\t")
                check(len(row) == 8 or len(row) == 9 and row[8] in EVENTS, "unsupported evidence row")
                pending.append(raw)
                yield row

        for item in parse_events(records(), virtual_calls=self.virtual_calls, implicit_faults=self.implicit_faults):
            yield item, pending
            pending = []
        check(not pending, "truncated managed records")

    def classify(self, row, event, added):
        _, source, caller, site, operand, dest, token, name = row
        is_service = event == "service"
        code = self._edge(*row[1:], event, added)
        if event == "enter":
            event = "direct" if source == self.app.sha else "nested"
        self.calls[added, dest, token, event] += 1
        if added and (event in ("direct", "nested") or is_service):
            self.edges[source, caller, site, operand, dest, token, event, code] += 1

    def consume(self, dispatches, retained, after, emit):
        pending = []
        row_no = 0
        for tree, original in self.parsed(after):
            first = row_no + 1
            row_no += len(original)
            typed = isinstance(tree, LinkedFrame)
            key = tree.row if typed else tree
            if typed:
                check(not pending, "orphan historical scalar call")
            elif key[1] != self.app.sha:
                pending.append(key)
                self.classify(key, "legacy", False)
                check(retained.readline() == original[0], "changed historical child")
                continue
            check(key[1] == self.app.sha, "non-Priority root")
            bound = next(dispatches, None)
            check(bound is not None, f"missing dispatch for managed row {first}")
            name, site, code, method, entry, caller = bound.newer
            check((key[0], *key[2:5], *key[6:8]) ==
                  (entry, caller, site, bound.visit[3], method, name), f"wrong managed root at {first}")
            outcome = tree.outcome if typed else "return"
            check(outcome == OUTCOME[code], f"wrong dispatch outcome at {bound.number}")
            if not typed:
                check(not bound.added, "a legacy return does not prove a new entry")
                parent = key
                while pending:
                    child = pending.pop()
                    check(child[0] == key[0] and child[1:3] == parent[5:7], "orphan historical child")
                    parent = child
                self.classify(key, "legacy", False)
            if not bound.added:
                for raw in original:
                    check(retained.readline() == raw, f"retained managed stream differs at {first}")
            else:
                self.counts["added_roots"] += 1
                self.counts["added_rows"] += len(original)
                self.sites[(*bound.visit, bound.older[1], bound.older[2], bound.older[3],
                            key[5], key[6], outcome)] += 1
                emit(bound, first, original)
            if typed:
                for item in tree.events():
                    self.classify(item.row, item.event, bound.added)
        check(not pending and not retained.read(1), "unpaired historical or missing retained calls")
        check(next(dispatches, None) is None, "orphan dispatch")
        self.counts["after_rows"] = row_no
        self.counts["before_rows"] = row_no - self.counts["added_rows"]

    def run(self, before, after, emit):
        with (before / "audit.tsv").open("rb") as old, (after / "audit.tsv").open("rb") as new, \
             (before / "managed.tsv").open("rb") as retained, (after / "managed.tsv").open("rb") as events:
            self.consume(self.routes(old, new), retained, events, emit)
