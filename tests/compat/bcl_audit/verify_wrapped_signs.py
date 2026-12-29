"""Run a paired Half.Sign and NFloat.Sign check on matching frozen host pairs.

Run from the source root with --baseline OLD --removed NEW --runtime FX
--input PRIOR --out FRESH. Use --fixtures ROOT to reuse the three previously
built oracle folders wrapped2, escape3 and sign-controls1. Without that option
the script builds independent .NET 10.0.14 fixtures in the fresh output.
This suite never publishes or changes a complete Priority ledger.
"""
import argparse
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from migration import require
import priority_wrapped_signs as priority
from scalar_cases import framework
import sign_controls
import wrapped_sign_escape as escape
import wrapped_sign_guard as guard
import wrapped_signs as wrapped


def inventory(folder):
    """Check file names and individual hashes in each frozen-build manifest."""
    manifest = folder / "ready.txt"
    text = manifest.read_text(encoding="utf-8-sig")
    rows = re.findall(r"(?m)^Path\s*:\s*([^\n]+)\nHash\s*:\s*([A-Fa-f0-9]{64})$",
                      text)
    require(len([line for line in text.splitlines() if line.strip()]) == 8 and
            len({Path(path.strip()).parent for path, _ in rows}) == 1, "mixed or extra frozen inventory rows")
    files = {Path(name.strip()).name: h.lower() for name, h in rows}
    require(len(rows) == 4 and set(files) == {"priority_plain.exe", "bcl_audit_host.exe",
                                             "bcl_core_signature.exe", "novaclr.lib"}, "wrong frozen inventory")
    hashes = {folder / name: value for name, value in files.items()}
    require(all(digest(p) == h for p, h in hashes.items()), "wrong frozen host or library")
    return {manifest: digest(manifest), **hashes}


def signatures(folder, runtime, path):
    image = runtime / "System.Private.CoreLib.dll"
    require(digest(image) == CORE, "wrong signature input")
    result = subprocess.run([folder / "bcl_core_signature.exe", image], capture_output=True, timeout=240)
    path.write_bytes(result.stdout + result.stderr)
    require(not result.returncode and not result.stderr, "signature probe failed")
    output = result.stdout.decode("utf8").splitlines()
    require(len(output) >= 2, "empty signature response")
    roots = re.fullmatch(r"PASS (\d+) public scalar targets and signature boundaries", output[0])
    totals = re.fullmatch(r"PASS (\d+) registered helpers, (\d+) reloaded mutations, .*", output[-1])
    require(roots and totals, "missing signature counters")
    checks = [line for line in output[1:-1] if line.startswith("PASS ")]
    refusals = [line for line in output[1:-1] if line.startswith("REJECT ")]
    require((len(checks), len(refusals)) == tuple(map(int, totals.groups())) and
            len(checks) + len(refusals) + 2 == len(output), "wrong signature counters")
    return int(roots[1]), checks, refusals


def compare_signatures(old, new):
    helpers = [f"PASS {name} {0x06000000 + row}" for name, row in (
        ("System.Half::Sign", 0x151C), ("System.Runtime.InteropServices.NFloat::Sign", 0x7DED),
        ("System.Half::IsNaN", 0x1482), ("System.Half::IsNegative", 0x1484), ("System.Half::IsZero", 0x1489))]
    rejected = ["REJECT " + label for label in ("wrong Half TypeDef", "wrong NFloat TypeDef",
                "wrong Half Sign result", "widened Half.IsZero access", "synchronized Half.IsNaN",
                "wrong NFloat layout")]
    require(new[0] == old[0] + 2, "wrong public target delta")
    for before, after, added in zip(old[1:], new[1:], (helpers, rejected), strict=True):
        require(not set(before).intersection(added) and
                [line for line in after if line not in added] == before and
                [line for line in after if line in added] == added, "registered signature delta changed")
    print("PASS signatures", old[0], "->", new[0], len(new[1]), "definitions", len(new[2]), "mutations",
          flush=True)


def adjacent(before, after, runtime, fixture, out):
    """Compare constrained, integral and Decimal controls outside the two migrated wrappers."""
    dll = fixture / "caller/bin/Release/net10.0/SignControls.dll"
    rows = {}
    expected = {"GenericSingle": "0C00004D", "GenericDouble": "0D00004D", "GenericInt32": "0000004D"}
    for line in (fixture / "oracle.tsv").read_text(encoding="utf8").splitlines():
        owner, name, *answers = line.split("\t")
        if name.startswith("Wrapped"):
            continue
        require(owner == "Entry" and name not in rows and len(answers) == len(INPUTS), "wrong control row")
        rows[name] = list(map(int, answers))
    require(rows.keys() == set(expected) | {"Integral", "Integral64", "Decimal"}, "wrong adjacent inventory")
    base = None
    for phase, hosts in (("baseline", before), ("removed", after)):
        for mode in ("fixed", "facade"):
            images = framework(runtime)
            if mode == "facade":
                images = [runtime / "System.Runtime.InteropServices.dll", *images]
            label = phase + "-" + mode
            actual, dispatch, log = invoke(hosts, out, label, images, dll, rows)
            require(actual == {(n, x): (v, 0) for n, answers in rows.items()
                               for x, v in zip(INPUTS, answers, strict=True)}, "wrong adjacent result")
            seen = [(owner, operand, entry) for owner, _, code, operand, entry, _ in dispatch if code == "10119"]
            require(seen == [("Entry::Generic", operand, "Entry::" + key) for key, operand in expected.items()
                             for _ in INPUTS], "generic adapter or closed argument drift")
            pair = actual, dispatch, log.read_bytes()
            if base is None:
                base = pair
            require(pair == base, "adjacent result, dispatch or managed event drift")
            print("PASS adjacent", label, len(actual), "rows", len(dispatch), "dispatches",
                  len(pair[-1].splitlines()), "managed events", flush=True)


def dependencies(hosts, runtime, fixture, out):
    """Check the two forwarding assemblies independently and in reverse load order."""
    dll, rows, sites = wrapped.read_fixture(fixture)
    other, core = framework(runtime)
    interop = runtime / "System.Runtime.InteropServices.dll"
    require(digest(interop) == priority.INTEROP, "wrong interop facade")
    for kind in ("Half", "NFloat"):
        method = kind + "_0_1"
        sample = {method: rows[method]}
        for name, files in (("none", []), ("core", [core]), ("runtime", [other]),
                            ("interop", [interop]), ("reverse", [core, other, interop])):
            label = kind + "-" + name
            actual, dispatch, log = invoke(hosts, out, label, files, dll, sample)
            if name == "reverse" or (kind == "NFloat" and name in ("none", "core", "runtime")):
                require(actual == {(method, x): (v, 0) for x, v in zip(INPUTS, sample[method], strict=True)},
                        label + " wrong dependency result")
                mode = "facade" if name == "reverse" else "legacy"
                wrapped.check(rows, sites, digest(dll), dispatch, log, mode, sample)
            else:
                require(set(actual.values()) == {(-(1 << 31), 5)} and not dispatch and not log.read_bytes(),
                        label + " expected a clean refusal before dispatch")
            print("PASS dependency", label, len(actual), "rows", len(dispatch), "dispatches",
                  len(log.read_bytes().splitlines()), "events", flush=True)


def verify(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    snapshots = {}
    for folder in (args.baseline, args.removed):
        snapshots.update(inventory(folder))
    for name in ("bcl_audit_host.exe", "priority_plain.exe", "bcl_core_signature.exe", "novaclr.lib"):
        require(snapshots[args.baseline / name] != snapshots[args.removed / name], "reused frozen artifact " + name)
    compare_signatures(signatures(args.baseline, args.runtime, out / "old.log"),
                       signatures(args.removed, args.runtime, out / "new.log"))

    def directory(name):
        location = out / name
        location.mkdir()
        return location

    fixtures = {}
    for name, builder in (("wrapped2", wrapped.prepare), ("escape3", escape.prepare),
                          ("sign-controls1", sign_controls.prepare)):
        if args.fixtures:
            folder = args.fixtures / name
        else:
            folder = directory(name)
            builder(folder)
        fixtures[name] = folder
        for path in [folder / "oracle.tsv", *folder.glob("sites.tsv"),
                     *(folder / "caller/bin/Release/net10.0").glob("*.dll")]:
            snapshots[path] = digest(path)
    (out / "suite.sha256").write_text("".join(f"{h}  {p}\n" for p, h in snapshots.items()), encoding="utf8")
    priority.verify(argparse.Namespace(input=args.input, runtime=args.runtime, baseline=args.baseline,
                                      prefer=None, removed=args.removed, out=out / "priority"))
    wrapped.verify(args.baseline, None, args.removed, args.runtime, fixtures["wrapped2"], directory("bits"))
    adjacent(args.baseline, args.removed, args.runtime, fixtures["sign-controls1"], directory("adjacent"))
    dependencies(args.removed, args.runtime, fixtures["wrapped2"], directory("dependencies"))
    guard.verify(args.removed, args.runtime, fixtures["wrapped2"], out / "guard")
    escape.verify(args.removed, args.runtime, fixtures["escape3"], directory("escape"))
    require(all(digest(p) == h for p, h in snapshots.items()), "a frozen input changed")
    print("PASS paired Sign suite. The optional facade is outside the fixed ledger.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("input", "runtime", "baseline", "removed", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--fixtures", type=Path)
    verify(parser.parse_args())
