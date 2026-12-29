"""Replay the wrapped predicates on the five Y41 caller entries.

Only the fixed group can project an index. The full index and complete captures
belong to a later integrated build. Do not propagate the optional facade group.
"""
import argparse
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory

from classification_cases import children as scalar_children
from decimal_cases import INPUTS
from float_powers import power_children
from priority_replay import CORE_SHA, Migration, digest, require, rows, signed


INDEX = "299dd66afe37d5a59515b8260d2a59916b56f7422e26f9cf47e456f35505fe95"
BASE = ("ad2fbc84094b07358e208c7c082a148b0f0ad824c49c1d45b2317c5dffc4e82b",
        "3fe0a5d9b56018746cacbd8ae00e2ca9c7bd0c3ffcfd6c5cbf0dca38d7f5eb9b")
SITES = "e47a1b23b46f5833cb439c4c53a08a4d1869ffa2c6aa2dddae097771fad8df71"
MIXED = {"Half.IsNaN", "Half.IsNegative"}
HALF_CONTROLS = {"Half.IsRealNumber", "Half.IsPow2"}

# Predicate, Half/NFloat/Double MethodDef rows, MathScalar operation.
SPECS = {
    "IsFinite": (0x1480, 0x7D8C, 0x120B, 0x37),
    "IsInfinity": (0x1481, 0x7D8D, 0x120C, 0x38),
    "IsNaN": (0x1482, 0x7D8E, 0x120D, 0x39),
    "IsNegative": (0x1484, 0x7D8F, 0x120F, 0x3D),
    "IsNegativeInfinity": (0x1485, 0x7D90, 0x1210, 0x40),
    "IsNormal": (0x1486, 0x7D91, 0x1211, 0x41),
    "IsPositiveInfinity": (0x1487, 0x7D92, 0x1212, 0x3F),
    "IsSubnormal": (0x1488, 0x7D93, 0x1213, 0x42),
    "IsPositive": (0x152A, 0x7DFB, 0x129E, 0x3E),
    "IsPow2": (0x14D5, 0x7DAB, 0x1243, 0x2F),
    "IsRealNumber": (0x152B, 0x7DFC, 0x129F, 0x43),
}


def declaration(kind, method):
    native = kind == "NFloat"
    owner = "System.Runtime.InteropServices.NFloat" if native else "System.Half"
    assembly = "System.Runtime.InteropServices" if native else "System.Runtime"
    identity = signed.DECLARATION["assembly_identity"].replace("System.Runtime,", assembly + ",")
    row = SPECS[method]
    handler = row[-1] * 256 + (0x84 if native else 0x81)
    return dict(signed.DECLARATION, type=owner, name=method, task="TASK-043" if native else "TASK-034",
                assembly_identity=identity, tokens=f"06{row[int(native)]:06X}",
                signature=f"cc=00 arity=0 required=1 (valuetype [{assembly}]{owner})->Boolean",
                handler_ids=f"MathScalar/{handler:08X}")


def children(site, visit):
    kind, name = site.key.split(".")
    require(0 <= visit < len(INPUTS), "wrong predicate visit")
    if kind == "Half":
        return
    _, caller, row, _ = SPECS[name]
    token = f"06{row:06X}"
    child = [site.entry, CORE_SHA, f"06{caller:06X}", "IL_0006", token, CORE_SHA, token, "System.Double::" + name]
    yield child + ["enter"]
    if name == "IsPow2":
        # NativeFloat25Cases.Classification selects -0, epsilon, NaN, -infinity, +infinity.
        require(site.entry == "NativeFloat25Cases::Classification", "unrecognized IsPow2 source")
        bits = (1 << 63, 1, 0xFFF8000000000000, 0xFFF0000000000000, 0x7FF0000000000000)
        yield from power_children(site.entry, "Double", bits[visit])
    else:
        # The two sign-bit predicates have the same DoubleToInt64Bits child and different callers.
        op = "IsPositive" if name == "IsNegative" else name
        yield from scalar_children(site.entry, token, "Double", op)
    yield child + ["return"]


class Predicates(Migration):
    def __init__(self, facade=False):
        self.facade = facade
        direct = {kind + "." + name: declaration(kind, name)
                  for kind in ("Half", "NFloat") for name in SPECS}
        controls = set(HALF_CONTROLS)
        if not facade:
            controls.update(key for key in direct if key.startswith("NFloat."))
        super().__init__(direct, controls, lambda site: len(INPUTS), children, self.details)
        # The direct routes above are native. Two prior declarations also have
        # original internal uses in Half.Sign. Preserve both classifications in
        # the before column and verify the exact prior handler in classify().
        for key in MIXED:
            self.declarations[key].update(before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL")
        physical = "".join(f"{s.key} {s.entry} {s.caller} {s.offset} {s.raw}\n" for s in self.sites)
        require(len(self.sites) == 27 and sha256(physical.encode()).hexdigest() == SITES, "wrong predicate sites")

    def details(self, key, counts):
        selected = [s for s in counts if s.key == key]
        total = sum(len(list(self.events(s, i))) for s in selected for i in range(counts[s]))
        return {"events": str(total)}

    def classify(self, table, counts):
        require(not self.facade, "optional facade cannot alter fixed declarations")
        return super().classify(table, counts)


def streams(folder, mode):
    return [folder / (mode + "." + label + ".tsv") for label in ("dispatch", "managed")]


def compare(baseline, prefer, removed, index, out):
    require(digest(index) == INDEX, "wrong Y41 declarations")
    fixed = Predicates()
    for mode, batch in (("fixed", fixed), ("facade", Predicates(True))):
        paths = streams(baseline, mode)
        require(tuple(map(digest, paths)) == BASE, "wrong Y41 subset")
        left, prior = [path.read_bytes().splitlines(keepends=True) for path in paths]
        require((len(left), len(prior)) == (522, 120), "wrong baseline counts")
        for phase, folder in (("prefer", prefer), ("removed", removed)):
            right, current = [path.read_bytes().splitlines(keepends=True) for path in streams(folder, mode)]
            visits = batch.compare(left, right, prior, current)
            changes = batch.changes(visits)
            direct = sum(int(row["direct"]) for row in changes)
            events = sum(int(row["events"]) for row in changes)
            expected = (125, 780, 20) if batch.facade else (60, 120, 9)
            require((direct, events, len(changes)) == expected and events == len(current) - len(prior),
                    "unexpected wrapper event totals")
            if not batch.facade:
                verified = visits
            print("PASS", mode, phase, direct, "roots", visits.total() - direct, "retained",
                  events, "new events", flush=True)
    require(not out.exists(), "output already exists")
    out.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=out.parent) as tmp:
        result = Path(tmp) / "projection"
        result.mkdir()
        fixed.project(index, verified, result)
        changes = list(rows(result / "changes.csv"))
        require(len(changes) == 9 and {x["name"] for x in changes if x["before"] == "NATIVE+ORIGINAL"} ==
                {"IsNaN", "IsNegative"} and all(x["after"] == "ORIGINAL" and not x["handler_ids"] for x in changes),
                "wrong mixed transitions")
        require(digest(index) == INDEX, "changed Y41 declarations")
        result.rename(out)
    print("PASS projection from fixed subset only")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("baseline", "prefer", "removed", "index", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    compare(**vars(parser.parse_args()))
