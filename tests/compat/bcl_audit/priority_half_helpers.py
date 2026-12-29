"""Replay the extra Half predicates and all direct uses of their two public helpers.

This index is an isolated projection from the first predicate experiment.
Do not use this script to publish a fixed-group ledger.
"""
import argparse
from hashlib import sha256
from pathlib import Path

from decimal_cases import INPUTS
from priority_float_signs import capture
from priority_replay import CORE_SHA, Migration, digest, require, rows, signed
from priority_wrapped_predicates import declaration
from scalar_cases import framework
from wrapped_predicates import BASIC


INDEX = "232f87d7992cfaae571f06926bc6976108305a4436f1d7fb76e1eafe1f43aa58"
SITES = "a898ca5396720d7f4c082963d92b84e51d7d6a36c6c992034834463440947db6"
HELPERS = {
    "HalfToUInt16Bits": ("060014D5", "IL_0001", 500),
    "op_Equality": ("0600152B", "IL_0002", 10),
}


def declarations():
    direct = {name: declaration("Half", name) for name in ("IsRealNumber", "IsPow2")}
    arg = "valuetype [System.Runtime]System.Half"
    direct["op_Equality"] = dict(signed.DECLARATION, task="TASK-034", type="System.Half", name="op_Equality",
        signature=f"cc=00 arity=0 required=2 ({arg},{arg})->Boolean", tokens="0600147E",
        handler_ids="MathScalar/00006B81")
    direct["HalfToUInt16Bits"] = dict(signed.DECLARATION, task="TASK-047", type="System.BitConverter",
        name="HalfToUInt16Bits", signature=f"cc=00 arity=0 required=1 ({arg})->UInt16", tokens="06000D53",
        handler_ids="BitConverter/00000037")
    return direct


def children(site, visit):
    require(0 <= visit < len(INPUTS) and site.entry == "Math24Cases::Classify", "wrong Half source")
    # Exact bit operands of Math24Cases.Classify in the locked Priority assembly.
    value = (0x400, 1, 0x8000, 0xFC00, 0x7E35)[visit]

    def edge(parent, offset, token, method, action):
        return [site.entry, CORE_SHA, parent, offset, token, CORE_SHA, token, "System." + method, action]

    def leaf(*args):
        return [edge(*args, action) for action in ("enter", "return")]

    if site.key == "IsRealNumber":
        eq = ("0600152B", "IL_0002", "0600147E", "Half::op_Equality")
        yield edge(*eq, "enter")
        yield from leaf("0600147E", "IL_0001", "06001482", "Half::IsNaN")
        if value & 0x7FFF <= 0x7C00:
            yield from leaf("0600147E", "IL_0009", "06001482", "Half::IsNaN")
        yield edge(*eq, "return")
        return
    require(site.key == "IsPow2", "wrong Half predicate")
    yield from leaf("060014D5", "IL_0001", "06000D53", "BitConverter::HalfToUInt16Bits")
    if not 0 < value < 0x8000:
        return
    yield from leaf("060014D5", "IL_000F", "06001478", "Half::ExtractBiasedExponentFromBits")
    yield from leaf("060014D5", "IL_0016", "06001479", "Half::ExtractTrailingSignificandFromBits")
    if value >= 0x400:
        return
    outer = ("060014D5", "IL_0020", "06002778", "UInt16::PopCount")
    inner = ("06002778", "IL_0001", "06002CFD", "Numerics.BitOperations::PopCount")
    yield edge(*outer, "enter")
    yield edge(*inner, "enter")
    yield edge("06002CFD", "IL_0000", "06007841", "Runtime.Intrinsics.X86.Popcnt::get_IsSupported", "service")
    yield from leaf("06002CFD", "IL_0012", "06002D14", "Numerics.BitOperations::<PopCount>g__SoftwareFallback|22_0")
    yield edge(*inner, "return")
    yield edge(*outer, "return")


class HalfCalls(Migration):
    def __init__(self):
        super().__init__(declarations(), set(HELPERS), lambda s: len(INPUTS), children, self.details)
        sites = "".join(f"{s.key} {s.entry} {s.caller} {s.offset} {s.raw} {self.expected[s]}\n" for s in self.sites)
        require(len(self.sites) == 104 and sha256(sites.encode()).hexdigest() == SITES, "wrong helper inventory")

    def routes(self, site):
        if site.key == "HalfToUInt16Bits":
            route = site.dispatch("100A3", "00000037")
            return route, route
        return super().routes(site)

    def details(self, key, counts):
        n = sum(len(list(self.events(s, i))) for s in counts if s.key == key for i in range(counts[s]))
        return dict(nested="0", nested_site="", controls="0", events=str(n))

    def changes(self, counts):
        changes = super().changes(counts)
        edges = self.edges(counts)
        for key, (caller, offset, expected) in HELPERS.items():
            row = self.declarations[key]
            retained = [s for s in counts if s.key == key]
            n = sum(counts[s] for s in retained)
            require(n == expected and edges[caller, offset, row["tokens"]] == 5, "wrong nested/retained count")
            calls = " ".join(f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in retained)
            changes.append(dict(row, after="NATIVE+ORIGINAL", prior_handler=row["handler_ids"], direct="0",
                                sites=calls, nested="5", nested_site=caller + "/" + offset,
                                controls=str(n), events="0"))
        return sorted(changes, key=lambda row: (row["type"], row["name"]))

    def classify(self, table, counts):
        changes, tasks = super().classify(table, counts)
        for row in table:
            if self.identities.get((row["module"], row["tokens"])) in HELPERS:
                row["after"] = "NATIVE+ORIGINAL"
                for task in (row["task"], "TOTAL"):
                    tasks[task]["NATIVE"] -= 1
                    tasks[task]["NATIVE+ORIGINAL"] += 1
        return changes, tasks


def verify(input, runtime, baseline, prefer, removed, index, out):
    out.mkdir(parents=True)
    batch = HalfCalls()
    require(digest(index) == INDEX, "wrong first predicate projection")
    for name, h in signed.INPUTS.items():
        require(digest(input / name) == h, "wrong Priority inputs")
    vb = runtime / "Microsoft.VisualBasic.Core.dll"
    require(digest(vb) == BASIC, "wrong VisualBasic")
    files = [vb, *framework(runtime)]
    deps = [arg for path in files for arg in ("--load", path)]
    expected = tuple({s.entry.replace("::", "\t").encode() + b"\t" for s in batch.sites})
    selected = [row for row in (input / "cases.tsv").read_bytes().splitlines(keepends=True) if row.startswith(expected)]
    require(len(expected) == len(selected) == 34, "wrong selected entries")
    cases = out / "cases.tsv"
    cases.write_bytes(b"".join(selected))
    image = input / "Priority.dll"
    hashes = {p: digest(p) for p in [image, cases, index, *files, *(folder / exe for folder in
              (baseline, prefer, removed) for exe in ("priority_plain.exe", "bcl_audit_host.exe"))]}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    left, prior = capture(baseline, out / "baseline", deps, image, cases, 34)
    print("PASS baseline", len(left), "dispatches", len(prior), "events", flush=True)
    for phase, hosts in (("prefer", prefer), ("removed", removed)):
        right, current = capture(hosts, out / phase, deps, image, cases, 34)
        visits = batch.compare(left, right, prior, current)
        delta = batch.changes(visits)
        require(len(current) == len(prior) + 77 and sum(int(row["events"]) for row in delta) == 77,
                "wrong event count")
        require(sum(int(row["direct"]) for row in delta) == 10 and sum(int(row["controls"]) for row in delta) == 510,
                "wrong direct vs retained")
        print("PASS", phase, len(right), "dispatches", len(current), "events", visits.total(), "checked visits", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input changed")
    result = out / "projection"
    result.mkdir()
    batch.project(index, visits, result)
    require(len(list(rows(result / "changes.csv"))) == 4, "wrong projection")
    print("PASS independent projection for extra Half predicates")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for field in ("input", "runtime", "baseline", "prefer", "removed", "index", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    verify(**vars(parser.parse_args()))
