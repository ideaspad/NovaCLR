"""Offline join for closed Priority call sites, used by priority_span_history.py.

The .NET metadata reader supplies *only* the caller's MemberRefs and TypeSpecs.
An executed original call needs both a dispatch and a matching typed frame.
"""
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass, field
import json
import re

from priority_readonly import ARCHIVE, ARCHIVE_SHA, CORE_SHA, digest, priority, require, rows, signed, wire
from instances import GENERIC, PARAMETER, arguments
from linked_events import LinkedFrame, parse_events


CORE = "System.Private.CoreLib"
OUTCOME = {"20000": "return", "20001": "unwind"}


@dataclass(frozen=True, order=True)
class Site:
    token: str              # CoreLib MethodDef
    target: str
    element: str
    trace: tuple            # Priority caller, IL, opcode, MemberRef, entry, MethodDef
    binding: str

    @property
    def physical(self):
        return self.trace[5], self.trace[1]

    @property
    def frame(self):
        _, il, _, raw, entry, method = self.trace
        return entry, signed.IMAGE, method, il, raw, CORE_SHA, self.token, self.target


def identity(decl):
    owner, name, signature = (decl[k] for k in ("type", "name", "signature"))
    if decl["kind"] == "property":
        require(signature.startswith("cc=28 "), "expected an instance property")
        name, signature = "get_" + name, signature.replace("cc=28 ", "cc=20 ", 1)
    require(decl["kind"] in ("method", "property") and signature.startswith("cc=20 ") and
            decl["module"] == CORE and decl["static"] == "IL", "unsupported closed instance declaration")
    return decl["assembly_identity"], owner, name, signature


def element_of(call):
    scope = call["identity"].split(",")[0]
    owner = f"[{scope}]{call['type']}"
    text = call["instantiation"]
    match = GENERIC.fullmatch(text)
    require(match and match[1] == owner and text.startswith("valuetype ") and not PARAMETER.search(text),
            f"unresolved closed receiver {text}")
    args = arguments(match[2])
    require(args and len(args) == 1, f"wrong receiver arguments {text}")
    return args[0]


def bind(declarations, decoded, stamps):
    """Join all traced entries to actual decoded sites, including helper aliases."""
    expected = {identity(row): token for token, row in declarations.items()}
    require(len(expected) == len(declarations) and all(k == v["tokens"] for k, v in declarations.items()),
            "duplicate declaration or wrong token")
    names = {(key[1], key[2]) for key in expected}
    locations, members = {}, {}
    for call in decoded:
        if (call["type"], call["name"]) not in names:
            continue
        key = tuple(call[k] for k in ("identity", "type", "name", "signature"))
        require(key in expected and call["op"] == "28" and re.fullmatch("0A[0-9A-F]{6}", call["token"]),
                f"unexpected signature or operand at {call['method']}/{call['site']}")
        token, element = expected[key], element_of(call)
        binding = priority.site(call)[3]
        require(members.setdefault(call["token"], binding) == binding, "conflicting MemberRef")
        where = call["method"], call["site"]
        require(where not in locations, "duplicate decoded IL location")
        locations[where] = call, token, element, binding

    result, seen = {}, set()
    for stamp in stamps:
        caller, il, opcode, raw, entry, method, binding = stamp
        where = method, il
        if where not in locations:
            require(raw not in members, "unmatched closed MemberRef")
            continue
        call, token, element, fingerprint = locations[where]
        require((caller, opcode, raw, binding) == (call["caller"], call["op"], call["token"], fingerprint),
                "closed call disagrees with archive")
        trace = tuple(stamp[:6])
        key = wire(trace)
        require(key not in result and entry, "duplicate or missing Priority entry")
        result[key] = Site(token, call["type"] + "::" + call["name"], element, trace, binding)
        seen.add(where)
    require(seen == locations.keys() and {s.token for s in result.values()} == declarations.keys(),
            "missing closed call site")
    return result


def inventory(inputs, declarations, work):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    archive = ARCHIVE / "priority-sites.csv"
    require(digest(archive) == ARCHIVE_SHA, "wrong Priority binding archive")
    summary_path = ARCHIVE / "priority-summary.json"
    require(digest(summary_path) == "2a49cff32c72e6f42a571a9b1208ae3419b479232165d565320250e4b53b5ead",
            "wrong Priority summary")
    summary = json.loads(summary_path.read_bytes())
    calls = priority.inspect(inputs / "Priority.dll", work)
    trace = priority.read_trace(inputs / "trace.tsv")
    decoded, stamps = priority.join(calls, trace, set(summary["entries"]))
    require(stamps == sorted([r[k] for k in (*priority.TRACE, "binding")] for r in rows(archive)),
            "decoded calls disagree with frozen Priority sites")
    return bind(declarations, decoded, stamps)


@dataclass(frozen=True, order=True)
class Route:
    code: str
    operand: str
    outcome: str
    handler: str = ""


@dataclass
class Summary:
    handlers_seen: set = field(default_factory=set)
    physical: set = field(default_factory=set)
    entries: set = field(default_factory=set)
    members: set = field(default_factory=set)
    native: int = 0
    returns: int = 0
    unwinds: int = 0

    def add(self, site, route, count):
        self.physical.add(site.physical)
        self.entries.add(site.trace)
        self.members.add(site.trace[3])
        if route.handler:
            self.handlers_seen.add(route.handler)
            self.native += count
        elif route.outcome == "return":
            self.returns += count
        else:
            self.unwinds += count

    @property
    def route(self):
        if self.returns or self.unwinds:
            return "NATIVE+ORIGINAL" if self.native else "ORIGINAL"
        return "NATIVE" if self.native else "UNKNOWN"

    @property
    def handlers(self):
        return " ".join(sorted(self.handlers_seen))


@dataclass
class Observations:
    visits: dict = field(default_factory=lambda: defaultdict(Counter))
    first: dict = field(default_factory=dict)
    nested: Counter = field(default_factory=Counter)
    sequence: list = field(default_factory=list)

    def grouped(self, key):
        result = defaultdict(Summary)
        for site, routes in self.visits.items():
            for route, count in routes.items():
                result[key(site)].add(site, route, count)
        return dict(result)

    def by_token(self):
        return self.grouped(lambda s: s.token)

    def declaration_routes(self):
        # A nested original edge is additional evidence for the declaration.
        # It has no place in a particular closed instance's direct-call totals.
        routes = {token: s.route for token, s in self.by_token().items()}
        for edge in self.nested:
            token = edge[5]
            routes[token] = "NATIVE+ORIGINAL" if "NATIVE" in routes[token] else "ORIGINAL"
        return routes


def roots(managed, tokens, nested):
    def records():
        for row in csv.reader((raw.decode("utf-8") for raw in managed), delimiter="\t"):
            if (len(row) == 9 and row[8] == "enter" and row[1] != signed.IMAGE and
                    row[5] == CORE_SHA and row[6] in tokens):
                # Child TypeSpecs do not appear in these frames. Never assign
                # them the type of a direct caller sharing the MethodDef.
                nested[tuple(row[1:8])] += 1
            yield row

    for root in parse_events(records()):
        # In legacy 8-column records, nested returns precede their parent.
        if isinstance(root, LinkedFrame):
            yield root
        elif root[1] == signed.IMAGE:
            yield root


def decode_dispatch(raw, site, handlers, stream, line):
    require(raw.endswith(b"\n") and b"\r" not in raw, f"malformed dispatch at {line}")
    row = raw[:-1].decode("utf-8").split("\t")
    caller, il, _, _, entry, method = site.trace
    require(len(row) == 6 and row[1] == il and row[4:] == [entry, method], f"wrong dispatch scope at {line}")
    owner, _, code, operand = row[:4]
    if code in OUTCOME:
        require((owner, operand) == (site.target, site.token), f"wrong original dispatch at {line}")
        root = next(stream, None)
        require(isinstance(root, LinkedFrame) and root.row == site.frame and root.outcome == OUTCOME[code],
                f"wrong original frame at {line}")
        return Route(code, operand, root.outcome)
    require(owner == caller and code in handlers and re.fullmatch("[0-9A-F]{8}", operand),
            f"wrong native dispatch at {line}")
    return Route(code, operand, "native", handlers[code] + "/" + operand)


def observe(audit, managed, sites, handlers):
    """Consume both streams in order, including unselected managed roots."""
    result = Observations()
    tokens = {s.token for s in sites.values()}
    member_refs = {s.trace[3].encode() for s in sites.values()}
    locations = {(s.trace[5].encode(), s.trace[1].encode()) for s in sites.values()}
    stream = roots(managed, tokens, result.nested)
    pending = None
    for line, raw in enumerate(audit, 1):
        if pending is not None:
            route = decode_dispatch(raw, pending, handlers, stream, line)
            result.visits[pending][route] += 1
            result.first.setdefault((pending, route), line)
            result.sequence.append((line, pending, route))
            pending = None
            continue
        pending = sites.get(raw)
        if pending is not None:
            continue
        if b"\t28\t0A" in raw:
            fields = raw.rstrip(b"\n").split(b"\t")
            require(len(fields) == 6 and fields[3] not in member_refs and
                    (fields[5], fields[1]) not in locations, f"unmatched closed call at {line}")
        if b"\t20000\t" in raw or b"\t20001\t" in raw:
            root = next(stream, None)
            require(root is not None, f"missing managed root at {line}")
            row = root.row if isinstance(root, LinkedFrame) else root
            require(not (row[5] == CORE_SHA and row[6] in tokens), f"unmatched original site at {line}")
    require(pending is None and result.visits.keys() == set(sites.values()), "incomplete closed site coverage")
    require(next(stream, None) is None, "extra managed roots")
    return result
