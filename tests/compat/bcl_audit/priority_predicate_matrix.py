"""Replay all wrapped classifications and their two helpers in a single Y41 transition.

Both host pairs must match the signed inputs. Only the fixed 39-entry subset
projects a private index. The optional facade has separate evidence and no ledger.
"""
import argparse
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory

from decimal_cases import INPUTS
from predicate_combined import nested
from priority_float_signs import capture
from priority_half_helpers import HELPERS, HalfCalls, declarations
from priority_replay import Migration, digest, require, rows, signed
from priority_wrapped_predicates import INDEX, MIXED, SPECS, declaration
from priority_wrapped_signs import WrappedMigration
from scalar_cases import framework
from wrapped_predicates import BASIC, INTEROP


SITES = "c5f5fffc41fd6124e250dd619b89398a3933d69159d98199752465d7f6d8bef2"
BASE = ("29d6dd2be784658935e7ef9cc8f273ba59ce1289dc21e93c06a981d06ce80dfb",
        "2b8548418bc17298c2cfdf52ffddd1ff118b835c9581ec2db16627815fc1305a")
RETAINED = {
    "IsInteger": (0x1528, 0x7DF9, 0x3A),
    "IsEvenInteger": (0x1526, 0x7DF7, 0x3B),
    "IsOddInteger": (0x1529, 0x7DFA, 0x3C),
}


class Matrix(HalfCalls):
    def __init__(self, facade=False):
        self.facade = facade
        direct = {key: row for key, row in declarations().items() if key in HELPERS}
        controls = set(HELPERS)
        for kind in ("Half", "NFloat"):
            native = kind == "NFloat"
            for name in SPECS:
                key = f"{kind}.{name}"
                direct[key] = declaration(kind, name)
                if native and not facade:
                    controls.add(key)
            for name, (half, wrapper, op) in RETAINED.items():
                key = f"{kind}.{name}"
                direct[key] = dict(declaration(kind, "IsFinite"), name=name,
                                   tokens=f"06{wrapper if native else half:06X}",
                                   handler_ids=f"MathScalar/{op * 256 + (0x84 if native else 0x81):08X}")
                controls.add(key)
        Migration.__init__(self, direct, controls, lambda s: len(INPUTS), nested, self.details)
        for key in MIXED:
            self.declarations[key].update(before="NATIVE+ORIGINAL", after="NATIVE+ORIGINAL")
        sites = "".join(f"{s.key} {s.entry} {s.caller} {s.offset} {s.raw} {self.expected[s]}\n" for s in self.sites)
        require(len(self.sites) == 135 and sha256(sites.encode()).hexdigest() == SITES, "wrong wrapper inventory")

    def details(self, key, counts):
        result = super().details(key, counts)
        if key == "Half.IsNaN":
            edges = self.edges(counts)
            calls = [(offset, edges["0600147E", offset, "06001482"]) for offset in ("IL_0001", "IL_0009")]
            require([n for _, n in calls] == [5, 4], "wrong nested IsNaN short circuit")
            result.update(nested="9", nested_site=" ".join(f"0600147E/{offset}/{n}" for offset, n in calls))
        return result

    def classify(self, table, counts):
        require(not self.facade, "the extra facade cannot change the fixed ledger")
        return super().classify(table, counts)


def check_sign_control(fixed, facade):
    # NativeFloat25Cases.Integers also calls Sign, which Y41 already executes
    # via NFloat -> Double -> Math when the forwarding facade is installed.
    # Replay that one previously migrated call, independent of every new root.
    signs = WrappedMigration(True)
    site, = [s for s in signs.sites if s.key == "NFloat" and s.entry == "NativeFloat25Cases::Integers"]
    signs.calls = {site.dispatch("28", site.raw): site}
    signs.expected = {site: len(INPUTS)}
    visits = signs.compare(fixed[0], facade[0], fixed[1], facade[1])
    require(visits[site] == 5 and len(facade[1]) - len(fixed[1]) == 30, "unexpected Y41 facade history")


def check_mode(batch, paths, folders, image, cases, out, fixed=None):
    mode = "facade" if batch.facade else "fixed"
    deps = [arg for path in paths for arg in ("--load", path)]
    name = out / (mode + "-before")
    left, prior = capture(folders[0], name, deps, image, cases, 39)
    if batch.facade:
        check_sign_control(fixed, (left, prior))
    else:
        observed = tuple(digest(name.with_suffix("." + key + ".tsv")) for key in ("dispatch", "managed"))
        require(observed == BASE and (len(left), len(prior)) == (3389, 173), "wrong signed Y41 subset")
    print("PASS", mode, "prior", len(left), "dispatches", len(prior), "events", flush=True)
    for phase, folder in zip(("prefer", "removed"), folders[1:], strict=True):
        right, current = capture(folder, out / (mode + "-" + phase), deps, image, cases, 39)
        visits = batch.compare(left, right, prior, current)
        delta = batch.changes(visits)
        direct = sum(int(row["direct"]) for row in delta)
        events = sum(int(row["events"]) for row in delta)
        expected = (135, 857, 24) if batch.facade else (70, 197, 13)
        require((direct, events, len(delta)) == expected and visits.total() == 675 and
                len(current) - len(prior) == events, "wrong migration totals")
        print("PASS", mode, phase, direct, "roots", visits.total() - direct, "controls", events, "added", flush=True)
    return visits, (left, prior)


def verify(input, runtime, baseline, prefer, removed, index, out):
    out.mkdir(parents=True)
    fixed = Matrix()
    for name, checksum in signed.INPUTS.items():
        require(digest(input / name) == checksum, "wrong Priority inputs")
    require(digest(index) == INDEX, "wrong Y41 ledger")
    basic = runtime / "Microsoft.VisualBasic.Core.dll"
    interop = runtime / "System.Runtime.InteropServices.dll"
    require((digest(basic), digest(interop)) == (BASIC, INTEROP), "wrong runtime")
    files = [basic, *framework(runtime)]
    targets = tuple({s.entry.replace("::", "\t").encode() + b"\t" for s in fixed.sites})
    selected = [row for row in (input / "cases.tsv").read_bytes().splitlines(keepends=True) if row.startswith(targets)]
    require(len(targets) == len(selected) == 39, "wrong entries")
    cases = out / "cases.tsv"
    cases.write_bytes(b"".join(selected))
    image = input / "Priority.dll"
    folders = (baseline, prefer, removed)
    hosts = [base / exe for base in folders for exe in ("priority_plain.exe", "bcl_audit_host.exe")]
    hashes = {p: digest(p) for p in [image, cases, index, interop, *files, *hosts]}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    counts, history = check_mode(fixed, files, folders, image, cases, out)
    check_mode(Matrix(True), [interop, *files], folders, image, cases, out, history)
    require(all(digest(p) == h for p, h in hashes.items()), "changed inputs")
    with TemporaryDirectory(dir=out) as tmp:
        project = Path(tmp) / "projection"
        project.mkdir()
        fixed.project(index, counts, project)
        delta = list(rows(project / "changes.csv"))
        require({r["name"] for r in delta if r["before"] == "NATIVE+ORIGINAL"} == {"IsNaN", "IsNegative"} and
                {r["name"] for r in delta if r["after"] == "NATIVE+ORIGINAL"} == set(HELPERS),
                "wrong mixed transitions")
        project.rename(out / "projection")
    print("PASS isolated projection directly from Y41")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for key in ("input", "runtime", "baseline", "prefer", "removed", "index", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    verify(**vars(parser.parse_args()))
