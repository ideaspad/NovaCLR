"""Join constrained order calls to the two actual host streams and the CLI reference."""
from collections import Counter, defaultdict
import csv
from dataclasses import astuple, dataclass, fields
from pathlib import Path

from decimal_cases import CORE, digest
from migration import require


SLOTS = {"Max": ("06003271", "47"), "Min": ("06003274", "4A"), "Sign": ("06003277", "4D")}
FLOAT = {"System.Single": "0C", "System.Double": "0D"}
CONTROLS = {"Entry::IntControl", "Entry::FloatControl", "Entry::Direct"}


@dataclass(frozen=True)
class Site:
    outer: str
    caller_token: str
    outer_il: str
    outer_operand: str
    inner: str
    inner_token: str
    constraint: str
    site: str
    member: str
    slot: str
    operation: str
    receiver: str
    target: str
    helper: str

    @property
    def entry(self):
        return "Entry::Callback" if self.outer == "Entry::Next" else self.outer

    @property
    def prefix(self):
        return f"IL_{int(self.site[3:], 16) - 6:04X}"

    @property
    def outer_call(self):
        return self.outer, self.outer_il, "28", self.outer_operand, self.entry, self.caller_token

    @property
    def inner_call(self):
        return self.inner, self.site, "28", self.member, self.entry, self.inner_token

    @property
    def count(self):
        guarded = self.outer in ("Entry::Before", "NumericWide32Cases::GenericPositive")
        return 4 if guarded or (self.outer == "Entry::Caught" and self.operation == "Min") else 5

    @property
    def target_name(self):
        return self.receiver + "::" + self.operation

    def outcome(self):
        if self.receiver in FLOAT:
            code = FLOAT[self.receiver] + "0000" + SLOTS[self.operation][1]
            return self.inner, self.prefix, "10119", code, self.entry, self.inner_token
        at = self.site if self.receiver == "System.Int32" else self.prefix
        return self.target_name, at, "20000", self.target, self.entry, self.inner_token

    def events(self, image):
        if self.receiver in FLOAT:
            return []
        children = []
        parent = self.target
        if self.helper != "-":
            for step in self.helper.split(","):
                il, token, owner = step.split(":")
                children.append((self.entry, CORE, parent, il, token, CORE, token, owner + "::" + self.operation))
                parent = token
        legacy = self.receiver == "System.Int32"
        call = (self.entry, image, self.inner_token, self.site if legacy else self.prefix,
                self.member, CORE, self.target, self.target_name)
        if legacy:
            require(len(children) == 1, "unexpected I4 helpers")
            return [*children, call]
        stack = [call, *children]
        return [(*row, "enter") for row in stack] + [(*row, "return") for row in reversed(stack)]


def load(path, count):
    header, *raw = path.read_text(encoding="utf8").splitlines()
    require(digest(Path(header)) == CORE, "wrong reference implementation")
    sites = [Site(*line.split("\t")) for line in raw]
    require(len(sites) == len(set(sites)) == count, "unexpected or duplicate reference site")
    for s in sites:
        require(s.operation in SLOTS and s.slot == SLOTS[s.operation][0] and s.target.startswith("06") and
                s.target not in {k[0] for k in SLOTS.values()} and s.constraint.startswith("1B") and
                s.member.startswith("0A") and s.outer_operand.startswith(("0A", "2B")), "wrong slot or MethodDef")
    return sites


def rows(path):
    return [tuple(row.split("\t")) for row in path.read_text(encoding="utf8").splitlines()]


def check_callbacks(dispatch, sites):
    next_call = next(s.outer_call for s in sites if s.outer == "Entry::Next")
    catch_call = next(s.outer_call for s in sites if s.outer == "Entry::Caught" and s.operation == "Min")
    for site in (s for s in sites if s.inner == "Entry::Relay"):
        suffix = (site.entry, site.inner_token)
        expected = [(site.inner, "IL_000D", "6F", "0A00001D", *suffix),
                    (site.inner, "IL_000D", "1000A", "00000000", *suffix)]
        positions = [i for i, row in enumerate(dispatch) if row == site.outcome()]
        for occurrence, pos in enumerate(positions):
            require(dispatch[pos + 1:pos + 3] == expected, "wrong callback dispatch")
            if site.entry == "Entry::Callback" or occurrence:
                follow = next_call if site.entry == "Entry::Callback" else catch_call
                require(dispatch[pos + 3:pos + 4] == [follow], "wrong callback continuation")


def join(sites, dispatch, managed, image, priority=False):
    # The same entry calls the same open MemberRef under multiple closed
    # types. Only its observed outer call can distinguish those activations.
    bindings = defaultdict(dict)
    inner = set()
    for item in sites:
        table = bindings[item.outer_call]
        require(item.inner_call not in table, "ambiguous open site")
        table[item.inner_call] = item
        inner.add(item.inner_call)
    outer_counts = Counter(r for r in dispatch if r in bindings)
    expected_outer = {s.outer_call: 5 if s.entry == "NumericWide32Cases::GenericPositive" else s.count
                      for s in sites}
    require(outer_counts == expected_outer, "wrong outer activations")
    active = None
    visits = Counter()
    expected = []
    for i, line in enumerate(dispatch):
        require(len(line) == 6, "wrong dispatch field count")
        if line in bindings:
            active = line
        if line not in inner:
            continue
        require(active is not None and line in bindings[active], "wrong closed caller")
        site = bindings[active][line]
        require(i + 1 < len(dispatch) and dispatch[i + 1] == site.outcome(), "wrong constrained result")
        visits[site] += 1
        expected.extend(site.events(image))
    require(visits == {s: s.count for s in sites}, "missing or repeated activation")
    forbidden = {s.slot for s in sites}
    for row in managed:
        require(len(row) in (8, 9) and not (row[5] == CORE and row[6] in forbidden), "unexpected interface body")
    if priority:
        actual = [row for row in managed if row[0].startswith("NumericWide32Cases::") and
                  (row[6] in {s.target for s in sites} or row[2] in {s.target for s in sites})]
        require(len(expected) == 28 and visits.total() == 24, "wrong fixed order controls")
    else:
        actual = [row for row in managed if row[0] != "Entry::Direct"]
        check_callbacks(dispatch, sites)
        entries = {s.entry for s in sites} | CONTROLS
        require(all(r[4] in entries for r in dispatch), "unknown application entry")
        outcomes = Counter(r for r in dispatch if r[4] != "Entry::Direct" and r[2] in ("20000", "20001", "10119"))
        expected_outcomes = Counter(s.outcome() for s in sites for _ in range(s.count))
        require(outcomes == expected_outcomes, "missing or extra constrained dispatch")
        typed = {s.target for s in sites if s.entry not in CONTROLS}
        require(len(typed) == 27 and sum(n for s, n in visits.items() if s.entry not in CONTROLS) == 248,
                "wrong application order targets")
        require(len(expected) == 982 and len(managed) == 1032, "wrong application event count")
    require(actual == expected, "wrong image, target, operation, position or event sequence")
    return visits


def write_observed(path, cases):
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        header = ["map_target" if f.name == "target" else f.name for f in fields(Site)]
        writer.writerow(("sample", "image", *header, "route", "physical", "visits"))
        for label, image, visits in cases:
            for site, total in sorted(visits.items(), key=lambda item: astuple(item[0])):
                native = site.receiver in FLOAT
                writer.writerow((label, image, *astuple(site), "native" if native else "IL",
                                 "" if native else site.target, total))
