"""Check Half.Sign on the fixed Priority assembly, and NFloat.Sign with its facade.

For the archive, use --input PRIOR --index PREVIOUS/declarations.csv --before
BEFORE --after AFTER --out FRESH or --verify ARCHIVE. The independent exercise
uses --input PRIOR --runtime FX --baseline OLD [--prefer DUAL] --removed NEW
--out FRESH. The latter also tries System.Runtime.InteropServices.dll, without
counting any of those extra observations as fixed Priority visits.
"""
import argparse
from pathlib import Path
import sys

from float_signs import INPUTS, core_events
from priority_float_signs import capture
from priority_replay import CORE_SHA, Migration, Site, digest, parse_events, physical, require, run, signed
from scalar_cases import framework


# The complete frozen Y40 run anchors the fixed group. Interop is exercised separately.
AUDIT = "a2c23d0234c0f20d2df201247c9ede7310f076ed567d4304b08990e6f246c571"
MANAGED = "0735ec71af221c721d5cba00a4c7d6e7de873866eaad5a754019920caada6bc5"
INDEX = "578f2eae5407a9e57ca6ac34627e36a0ba0de7ddeafbbddb4c94c85f659d1769"
OUTPUTS = {
    "by-task.csv": "833d3d608c98fbe1cc14845114b39973908fb918b458d2274f8f9d5484541039",
    "changes.csv": "df819ee243edca0e9e2772cdb1c1d9104aff29025d257c16851e18652ce45362",
    "declarations.csv": "299dd66afe37d5a59515b8260d2a59916b56f7422e26f9cf47e456f35505fe95",
}
INTEROP = "bde2bb33524a73e2964cd47ddf753150d685b31ebb1c4779e66ca426b2b419bf"
NATIVE = "System.Runtime.InteropServices.NFloat"
WRAPPERS = {
    "Half": ("System.Half", "Sign", "0600151C", "00000181"),
    "NFloat": (NATIVE, "Sign", "06007DED", "00000184"),
    "IsNaN": ("System.Half", "IsNaN", "06001482", "00003981"),
    "IsNegative": ("System.Half", "IsNegative", "06001484", "00003D81"),
}
PREDICATES = {"IsNaN": ("IL_0001", 10), "IsNegative": ("IL_001E", 4)}


def declaration(key):
    owner, name, token, handler = WRAPPERS[key]
    assembly = "System.Runtime.InteropServices" if owner == NATIVE else "System.Runtime"
    result = "Int32" if name == "Sign" else "Boolean"
    identity = signed.DECLARATION["assembly_identity"].replace("System.Runtime,", assembly + ",")
    return dict(signed.DECLARATION, task="TASK-043" if owner == NATIVE else "TASK-034",
                assembly_identity=identity, type=owner, name=name, tokens=token,
                signature=f"cc=00 arity=0 required=1 (valuetype [{assembly}]{owner})->{result}",
                handler_ids="MathScalar/" + handler)


def wrapped_events(entry, kind, nan, zero):
    """Original calls inside the selected frame, in IL order."""
    def edge(caller, offset, token, name, event):
        return [entry, CORE_SHA, caller, offset, token, CORE_SHA, token, name, event]

    if kind == "NFloat":
        target = ["06007DED", "IL_0006", "06001290", "System.Double::Sign"]
        yield edge(*target, "enter")
        yield from core_events(entry, "Double", nan)
        yield edge(*target, "unwind" if nan else "return")
        return
    require(kind == "Half" and not (nan and zero), "bad Half input")
    token = "0600151C"
    checks = [("IL_0001", "06001482", "IsNaN")]
    if not nan:
        checks.append(("IL_0014", "06001489", "IsZero"))
        if not zero:
            checks.append(("IL_001E", "06001484", "IsNegative"))
    for offset, target, method in checks:
        for action in ("enter", "return"):
            yield edge(token, offset, target, "System.Half::" + method, action)
    if nan:
        resource = [token, "IL_0008", "06002182", "System.SR::get_Arithmetic_NaN"]
        yield edge(*resource, "enter")
        yield edge("06002182", "IL_0005", "06001F56", "System.SR::GetResourceString", "service")
        yield edge(*resource, "return")
        yield edge(token, "IL_000D", "06000CBA", "System.ArithmeticException::.ctor", "service")
        yield [entry, CORE_SHA, token, "IL_0012", "00000000", CORE_SHA, token, "System.Half::Sign", "throw"]


def fault(site):
    return site.entry in ("Math24Cases::InvalidOperations", "NativeFloat25Cases::InvalidInputs")


def children(site, visit):
    require(0 <= visit < len(INPUTS), "extra Sign visit")
    # Integer entry operands are (x % modulus) * 0.5f. Invalid entries always pass NaN.
    modulus = 17 if site.key == "Half" else 19
    yield from wrapped_events(site.entry, site.key, fault(site), not fault(site) and INPUTS[visit] % modulus == 0)


class WrappedMigration(Migration):
    def __init__(self, facade=False):
        controls = set(PREDICATES)
        if not facade:
            controls.add("NFloat")
        super().__init__({key: declaration(key) for key in WRAPPERS}, controls, lambda site: len(INPUTS),
                         children, self.details)
        require(set(self.sites) == {
            Site("Half", "Math24Cases::Integers", "06001088", "IL_0035", "0A002E1C"),
            Site("Half", "Math24Cases::InvalidOperations", "060010B0", "IL_0018", "0A002E1C"),
            Site("NFloat", "NativeFloat25Cases::Integers", "06001261", "IL_0035", "0A003513"),
            Site("NFloat", "NativeFloat25Cases::InvalidInputs", "0600125D", "IL_0018", "0A003513"),
            Site("IsNaN", "Math24Cases::Classify", "06001087", "IL_003D", "0A002E0F"),
            Site("IsNegative", "Math24Cases::Classify", "06001087", "IL_009F", "0A002E16"),
            Site("IsNegative", "Math28Cases::HalfMidpoints", "060010DB", "IL_005A", "0A002E16"),
        }, "wrong wrapped Sign inventory")

    def routes(self, site):
        old, new = super().routes(site)
        if site.key not in self.controls and fault(site):
            owner, _, token, _ = WRAPPERS[site.key]
            new = site.dispatch("20001", token, owner + "::Sign")
        return old, new

    def events(self, site, visit):
        if not fault(site) or site.key in self.controls:
            yield from super().events(site, visit)
            return
        owner, _, token, _ = WRAPPERS[site.key]
        root = [site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, token, owner + "::Sign"]
        tree = [root + ["enter"], *children(site, visit), root + ["unwind"]]
        require(len(list(parse_events(tree))) == 1, "unbalanced Sign exception")
        yield from map(physical, tree)

    def details(self, key, counts):
        selected = [s for s in counts if s.key == key]
        return dict(throws=str(sum(counts[s] for s in selected if fault(s))),
                    nested="0", nested_site="", native_controls="0",
                    events=str(sum(len(list(self.events(s, i))) for s in selected for i in range(counts[s]))))

    def changes(self, counts):
        delta = super().changes(counts)
        edges = self.edges(counts)
        require(edges["0600151C", "IL_0014", "06001489"] == 5, "wrong internal Half.IsZero visits")
        for key, (offset, visits) in PREDICATES.items():
            row = declaration(key)
            require(edges["0600151C", offset, row["tokens"]] == visits, "wrong Half predicate calls")
            controls = [s for s in self.sites if s.key == key]
            physical_sites = " ".join(f"{s.caller}/{s.offset}/{s.raw}/{counts[s]}" for s in controls)
            delta.append(dict(row, after="NATIVE+ORIGINAL", prior_handler=row["handler_ids"],
                              direct="0", sites=physical_sites, throws="0", nested=str(visits),
                              nested_site="0600151C/" + offset, native_controls=str(sum(counts[s] for s in controls)),
                              events="0"))
        return sorted(delta, key=lambda row: (row["type"], row["name"], row["signature"]))

    def classify(self, table, counts):
        require("NFloat" in self.controls, "facade exercise must not publish a fixed Priority ledger")
        delta, tasks = super().classify(table, counts)
        for row in table:
            if self.identities.get((row["module"], row["tokens"])) in PREDICATES:
                row["after"] = "NATIVE+ORIGINAL"
                for task in (row["task"], "TOTAL"):
                    tasks[task][row["before"]] -= 1
                    tasks[task][row["after"]] += 1
        return delta, tasks


migration = WrappedMigration()


def verify(args):
    inputs, out = args.input, args.out
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, "wrong Priority input")
    files = [args.runtime / "Microsoft.VisualBasic.Core.dll", *framework(args.runtime)]
    facade = args.runtime / "System.Runtime.InteropServices.dll"
    require(digest(facade) == INTEROP, "wrong interop facade")
    entries = {s.entry.replace("::", "\t").encode() + b"\t" for s in migration.sites}
    selected = [line for line in (inputs / "cases.tsv").read_bytes().splitlines(keepends=True)
                if line.startswith(tuple(entries))]
    require(len(selected) == len(entries), "missing Priority entries")
    out.mkdir(parents=True)
    cases = out / "cases.tsv"
    cases.write_bytes(b"".join(selected))
    stages = {"removed": args.removed}
    if args.prefer:
        stages = {"prefer": args.prefer, **stages}
    image = inputs / "Priority.dll"
    paths = [image, cases, facade, *files, *(folder / name for folder in (args.baseline, *stages.values())
                                          for name in ("priority_plain.exe", "bcl_audit_host.exe"))]
    hashes = {path: digest(path) for path in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    for mode, migration_case, images in (("fixed", migration, files),
                                         ("facade", WrappedMigration(True), [facade, *files])):
        deps = [item for path in images for item in ("--load", path)]
        base, prior = capture(args.baseline, out / (mode + "-baseline"), deps, image, cases, len(entries))
        for stage, hosts in stages.items():
            changed, events = capture(hosts, out / (mode + "-" + stage), deps, image, cases, len(entries))
            counts = migration_case.compare(base, changed, prior, events)
            delta = migration_case.changes(counts)
            n = sum(int(r["direct"]) for r in delta)
            added = sum(int(r["events"]) for r in delta)
            require((n, added) == ((10, 83) if mode == "fixed" else (20, 168)) and
                    added == len(events) - len(prior), "wrong Sign event delta")
            print("PASS", mode, stage, n, "Sign visits", len(base), "dispatches", len(prior),
                  "prior events", added, "added", sum(int(r["throws"]) for r in delta), "throws", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "changed Sign inputs")


if __name__ == "__main__":
    if any(a.split("=", 1)[0] in ("--runtime", "--baseline", "--prefer", "--removed") for a in sys.argv[1:]):
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument("--prefer", type=Path)
        for option in ("input", "runtime", "baseline", "removed", "out"):
            parser.add_argument("--" + option, required=True, type=Path)
        verify(parser.parse_args())
    else:
        run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
