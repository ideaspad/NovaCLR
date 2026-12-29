"""Require complete frames and replay their roots in audit.tsv order."""
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

from observed_targets_bindings import MODULES, PRIORITY, require, signed
from linked_events import LinkedFrame, parse_events


OUTCOME = {"20000": "return", "20001": "unwind"}


def dispatch_rows(stream):
    previous = None
    for number, raw in enumerate(stream, 1):
        if b"\t2000" in raw:
            name, site, code, token, entry, caller = raw.decode().rstrip("\r\n").split("\t")
            if code in OUTCOME:
                require(previous, f"orphan dispatch at {number}")
                _, off, opcode, operand, root, method = previous.decode().rstrip("\r\n").split("\t")
                require((site, entry, caller) == (off, root, method) and opcode in ("28", "6F", "73"),
                        f"wrong dispatch caller at {number}")
                yield entry, caller, site, operand, token, name, OUTCOME[code]
        previous = raw


@dataclass(frozen=True)
class Visit:
    entry: str
    source: str
    caller: str
    site: str
    operand: str
    target: tuple
    outcome: str
    legacy: bool

    @property
    def node(self):
        return self.target[:2]


class Observations:
    def __init__(self, bindings):
        self.bindings = bindings
        self.visits = Counter()
        self.services = Counter()
        self.faults = Counter()

    def visit(self, row, outcome, parent=None, legacy=False):
        target = self.bindings.checked(row, parent)
        self.visits[Visit(row[0], MODULES[row[1]], *row[2:5], target, outcome, legacy)] += 1
        return target

    def typed(self, root):
        stack = [(root, None)]
        while stack:
            item, parent = stack.pop()
            if isinstance(item, LinkedFrame):
                target = self.visit(item.row, item.outcome, parent)
                stack.extend((child, target) for child in reversed(item.children))
            elif item.event == "service":
                # A service may have IL. Even then it is never a managed entry.
                self.services[self.bindings.checked(item.row, parent, service=True)] += 1
            else:
                require(item.event in ("throw", "rethrow"), f"unreviewed event {item.event}")
                self.faults[item.event] += 1

    def read(self, managed, dispatch):
        returns = iter(dispatch)
        pending = []
        for root in parse_events(managed):
            if isinstance(root, LinkedFrame):
                require(not pending, "orphan legacy child before typed root")
                row, outcome = root.row, root.outcome
                self.typed(root)
            else:
                # Historical scalar returns are postorder, and these captures
                # use linear chains. Wait for the Priority root to close them.
                if root[1] != signed.IMAGE:
                    pending.append(root)
                    continue
                row, outcome = root, "return"
                parent = self.visit(root, outcome, legacy=True)
                while pending:
                    child = pending.pop()
                    require(child[0] == root[0], "wrong legacy entry")
                    parent = self.visit(child, outcome, parent, legacy=True)
            expected = (row[0], *row[2:5], *row[6:8], outcome)
            require(next(returns, None) == expected, f"unmatched dispatch for {expected}")
        require(not pending, "orphan legacy child without a parent")
        require(next(returns, None) is None, "orphan dispatch")

    def capture(self, directory):
        with (directory / "managed.tsv").open(encoding="utf8") as events, \
                (directory / "audit.tsv").open("rb") as audit:
            self.read((line.rstrip("\r\n").split("\t") for line in events), dispatch_rows(audit))


def builtin_names():
    source = Path("src/vm/typed/plan.h").read_text(encoding="utf8")
    body = source.split("enum class Builtin : uint16_t {")[1].split("};")[0]
    names = [name.strip() for name in body.strip().rstrip(",").split(",")]
    require(all(name.isidentifier() for name in names), "non-sequential Builtin table")
    return {f"{0x10000 + i:X}": name for i, name in enumerate(names)}


def native_hits(stream, sites, names, callers):
    """Only attribute a native route to the immediately preceding resolved call."""
    if not sites:
        return Counter()
    operands = {key[3].encode() for key in sites}
    counts = Counter()
    pending = None
    for raw in stream:
        cols = raw.rstrip(b"\r\n").split(b"\t")
        if pending:
            previous, target = pending
            pending = None
            caller, site, code, token, entry, method = (col.decode() for col in cols)
            if code not in OUTCOME:
                require(code in names and (caller, site, entry, method) ==
                        (previous[0], previous[1], previous[4], previous[5]), "wrong native route")
                counts[(*previous, names[code] + "/" + token, target)] += 1
        if cols[3] in operands and cols[2] in (b"28", b"6F", b"73"):
            fields = tuple(col.decode() for col in cols)
            target = sites.get((fields[5], fields[1], fields[2], fields[3]))
            if target:
                require(fields[0] == callers[PRIORITY, fields[5]], "native caller name mismatch")
                pending = fields, target
    require(not pending, "missing native route")
    return counts
