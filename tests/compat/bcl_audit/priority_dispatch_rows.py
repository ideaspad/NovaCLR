"""Read Priority outer visits and their managed intervals without loading whole captures."""
from collections import Counter, deque
from dataclasses import dataclass
from hashlib import sha256
import re

from priority_joint import CORE_SHA, INPUTS, VB_SHA, Replay, check
from joint_stream import NATIVE, OPS, OUTCOME, fields
from linked_events import CALL, METHOD, NAME, SITE, LinkedFrame


APP = INPUTS["Priority.dll"]
CALLEES = {CORE_SHA, VB_SHA}
FIELDS = {f"{code:02X}" for code in range(0x7B, 0x81)}
HEX = re.compile("[0-9A-F]{8}")
METRICS = ("audit_rows", "managed_rows", "visits", "dispatches", "delegates",
           "roots", "nested", "services", "legacy_rows")


@dataclass
class Root:
    row: tuple
    first: int
    raw: list
    kind: str
    outcome: str
    nested: int
    services: int

    def describe(self):
        return dict(root=self.row, first=self.first, last=self.first + len(self.raw) - 1,
                    kind=self.kind, outcome=self.outcome, nested=self.nested, services=self.services,
                    raw_sha256=sha256(b"".join(self.raw)).hexdigest())


@dataclass
class Visit:
    number: int
    visit: tuple
    occurrence: int
    route: tuple = ()
    root: Root | None = None

    @property
    def code(self):
        return self.route[2] if self.route else ""

    def matches(self, root):
        if root is None:
            return False
        name, site, code, method, entry, caller = self.route
        row = root.row
        return ((row[0], *row[2:5], *row[6:]) == (entry, caller, site, self.visit[3], method, name)
                and OUTCOME[code] == root.outcome)

    def describe(self):
        data = dict(visit_row=self.number, visit=self.visit, occurrence=self.occurrence)
        if self.route:
            data.update(dispatch_row=self.number + 1, dispatch=self.route)
        if self.root:
            data.update(self.root.describe())
        return data


class Lookahead:
    """Read at most one item beyond a mismatch. Never use resync to clear a failure."""
    def __init__(self, stream):
        self.stream = iter(stream)
        self.pending = deque()

    def peek(self, offset=0):
        while len(self.pending) <= offset:
            item = next(self.stream, None)
            if item is None:
                return None
            self.pending.append(item)
        return self.pending[offset]

    def pop(self):
        return self.pending.popleft()


def check_route(visit, route, n):
    caller, label, op, _, entry, method = visit
    name, pos, code, identity, owner, token = route
    check((entry, method) == (owner, token) and SITE.fullmatch(pos) and HEX.fullmatch(identity),
          f"wrong dispatch owner at audit.tsv:{n}")
    delta = int(label[3:], 16) - int(pos[3:], 16)
    check(delta in ((0, 6) if op in OPS else (0, 2, 3, 5)), f"wrong dispatch site at audit.tsv:{n}")
    if code in OUTCOME:
        check(op in OPS and METHOD.fullmatch(identity) and NAME.fullmatch(name),
              f"bad managed dispatch at audit.tsv:{n}")
    else:
        check(name == caller, f"wrong native caller at audit.tsv:{n}")


class Capture:
    def __init__(self, folder, rules):
        self.folder = folder
        self.parser = Replay(None, {}, **rules)
        self.stats = Counter(dict.fromkeys(METRICS, 0))
        self.hashes = {}

    def stream(self, name):
        h = sha256()
        with (self.folder / (name + ".tsv")).open("rb") as stream:
            for raw in stream:
                h.update(raw)
                self.stats[name + "_rows"] += 1
                yield raw
        self.hashes[name] = h.hexdigest()

    def visits(self):
        pending, seen = None, Counter()
        for n, raw in enumerate(self.stream("audit"), 1):
            row = fields(raw, 6)
            caller, label, code, operand, entry, method = row
            if code in OUTCOME or NATIVE.fullmatch(code):
                check(pending is not None, f"orphan dispatch at audit.tsv:{n}")
                check_route(pending.visit, row, n)
                pending.route = row
                self.stats["dispatches"] += 1
                self.stats["delegates"] += int(code == "1000A")
                yield pending
                pending = None
                continue
            check(NAME.fullmatch(caller) and NAME.fullmatch(entry) and SITE.fullmatch(label)
                  and METHOD.fullmatch(method) and method != "06000000" and operand[2:] != "000000"
                  and ((code in OPS and CALL.fullmatch(operand)) or
                       (code in FIELDS and HEX.fullmatch(operand) and operand[:2] in ("04", "0A"))),
                  f"bad physical visit at audit.tsv:{n}")
            if pending:
                yield pending
            seen[row] += 1
            self.stats["visits"] += 1
            pending = Visit(n, row, seen[row])
        if pending:
            yield pending

    def roots(self):
        prior, children, start = [], [], 1
        for item, raw in self.parser.parsed(self.stream("managed")):
            typed = isinstance(item, LinkedFrame)
            row = item.row if typed else item
            check(row[5] in CALLEES, f"unrecognized target at managed.tsv:{start}")
            if not typed and row[1] != APP:
                children.append(row)
                prior.extend(raw)
                continue
            check(row[1] == APP and not (typed and children), f"wrong managed root at managed.tsv:{start}")
            nested = services = 0
            if typed:
                for event in item.events():
                    check(event.row[5] in CALLEES, f"unrecognized child in managed.tsv tree at {start}")
                    nested += event.event == "enter" and event.row[1] != APP
                    services += event.event == "service"
            else:
                parent = row
                for child in reversed(children):
                    check(child[0] == row[0] and child[1:3] == parent[5:7], "orphan historical child")
                    parent = child
                self.stats["legacy_rows"] += len(raw) + len(prior)
            self.stats["roots"] += 1
            self.stats["nested"] += nested
            self.stats["services"] += services
            yield Root(row, start, prior + raw if prior else raw, "typed" if typed else "legacy",
                       item.outcome if typed else "return", nested, services)
            start += len(prior) + len(raw)
            prior, children = [], []
        check(not prior, "orphan historical return at EOF")

    def paired(self, orphan):
        roots = Lookahead(self.roots())
        try:
            for packet in self.visits():
                if packet.code in OUTCOME:
                    if not packet.matches(roots.peek()) and packet.matches(roots.peek(1)):
                        orphan(roots.pop())
                    if packet.matches(roots.peek()):
                        packet.root = roots.pop()
                yield packet
            while roots.peek():
                orphan(roots.pop())
        except ValueError as error:
            raise ValueError(f"{self.folder}: {error}") from error
