"""Replay the five floating-point Sign declarations of Priority batch 34.

For a paired replay: --input PRIOR --index Y33/declarations.csv --before
Y33-capture --after Y34-capture --out FRESH. Both captures must include plain
and audit host reports, error logs, dispatches and managed events. The
independent --verify ARCHIVE mode only checks compact tables.

For a six-entry rerun: --input PRIOR --runtime FX --baseline DIR --prefer DIR
--removed DIR --out FRESH. Each host directory needs priority_plain.exe and
bcl_audit_host.exe. This mode never publishes a complete ledger. Start in the
checkout root with Python 3.11 or newer. Failures exit nonzero.
"""
import argparse
from pathlib import Path
import subprocess
import sys

from float_signs import INPUTS, SIGN, core_events, shape
from priority_replay import CORE_SHA, Migration, Site, digest, parse_events, physical, require, run, signed
from scalar_cases import framework


# Hashes of the actual predecessor capture, followed by the calibrated tables.
AUDIT = "f1fa42c7bd97d42651cc68f1d4b426b94e33533354a5116a1c95a8d24161aea4"
MANAGED = "493c083382b076ae1d6b563f2f8ef0760ee7a7e23e6cf7bcd406b28ce0ce9d25"
INDEX = "e0e6fbe494cd5bd5231cb133f22575013467a41add28aa854ca7a07d7c9153f5"
OUTPUTS = {
    "by-task.csv": "a13f9abd6a209173d478230ca354ec84dc10bcc02d75419235894b35b7ce7704",
    "changes.csv": "9e6e040369bd7fbd8b6ec284543326af5e6f55ed592e925760374f6babf4affa",
    "declarations.csv": "8bb27fbb32df8501b2e41eb420ea474f4f229b58519a131d0a2bfc8dc4185a9c",
}


def declaration(key):
    kind, _, token, name, _, handler = shape(key)
    return dict(signed.DECLARATION, type=name.split("::")[0], name="Sign", tokens=token,
                signature=f"cc=00 arity=0 required=1 ({kind})->Int32",
                handler_ids="MathScalar/" + handler)


def fault(site, visit):
    # Decimal20Cases.Failures uses Double.NaN only for negative inputs.
    require(0 <= visit < len(INPUTS), "extra Sign visit")
    return site.entry == "Decimal20Cases::Failures" and INPUTS[visit] < 0


def children(site, visit):
    return core_events(site.entry, site.key, fault(site, visit))


class SignMigration(Migration):
    def __init__(self):
        super().__init__({key: declaration(key) for key in SIGN}, set(), lambda site: len(INPUTS),
                         children, self.details)
        require(set(self.sites) == {
            Site("MathD", "Decimal20Cases::DoubleMagnitude", "060006FF", "IL_00EB", "0A001668"),
            Site("MathD", "Decimal20Cases::Failures", "06000708", "IL_0035", "0A001668"),
            Site("MathS", "Decimal20Cases::FloatingBounds", "06000707", "IL_000B", "0A00169B"),
            Site("MathF", "Decimal20Cases::SingleMagnitude", "06000704", "IL_00B7", "0A001690"),
            Site("Double", "Math21Cases::DoubleBounds", "06001082", "IL_013F", "0A002DB5"),
            Site("Single", "Math21Cases::SingleBounds", "06001085", "IL_00FB", "0A002DF5"),
        }, "wrong Sign inventory")

    def checked_routes(self, right):
        # The same physical call returns for three inputs and unwinds for two.
        # Check the actual outcome before passing a uniform route to the
        # shared comparison, which also checks the exact per-input events.
        site, = (s for s in self.sites if s.entry == "Decimal20Cases::Failures")
        primary = site.dispatch("28", site.raw)
        _, normal = self.routes(site)
        _, _, token, target, _, _ = shape(site.key)
        thrown = site.dispatch("20001", token, target)
        pending = False
        visit = 0
        for line in right:
            if pending:
                require(line == (thrown if fault(site, visit) else normal), "wrong Sign outcome")
                pending = False
                visit += 1
                yield normal
            else:
                pending = line == primary
                yield line
        require(not pending and visit == len(INPUTS), "missing Sign outcome")

    def compare(self, left, right, prior, current):
        return super().compare(left, self.checked_routes(right), prior, current)

    def events(self, site, visit):
        if not fault(site, visit):
            yield from super().events(site, visit)
            return
        _, _, token, target, _, _ = shape(site.key)
        root = [site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, token, target]
        events = [root + ["enter"], *self.children(site, visit), root + ["unwind"]]
        require(len(list(parse_events(events))) == 1, "unbalanced Math.Sign failure")
        yield from map(physical, events)

    def details(self, key, counts):
        selected = [s for s in counts if s.key == key]
        forwarded = sum(n for (caller, _, _), n in self.edges(counts).items() if caller == SIGN[key][2])
        return dict(throws=str(sum(fault(s, i) for s in selected for i in range(counts[s]))),
                    nested_calls=str(forwarded),
                    events=str(sum(len(list(self.events(s, i))) for s in selected for i in range(counts[s]))))


migration = SignMigration()


def capture(hosts, prefix, deps, image, cases, count):
    paths = [prefix.with_suffix(".dispatch.tsv"), prefix.with_suffix(".managed.tsv")]
    reports = []
    for name in ("priority_plain", "bcl_audit_host"):
        output = paths if name == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (name + ".exe"), *deps, image, cases, *output],
                              capture_output=True, timeout=240)
        prefix.with_suffix("." + name + ".log").write_bytes(proc.stdout + proc.stderr)
        summary = f"methods={count} rows={count * len(INPUTS)} exceptions=0".encode()
        require(not proc.returncode and not proc.stderr and summary in proc.stdout, name + " bad result")
        reports.append(proc.stdout)
    require(reports[0] == reports[1], "Sign host disagreement")
    return tuple(p.read_bytes().splitlines(keepends=True) for p in paths)


def verify(args):
    inputs, out = args.input, args.out
    for filename, sha in signed.INPUTS.items():
        require(digest(inputs / filename) == sha, "wrong Priority input")
    image = inputs / "Priority.dll"
    files = [args.runtime / "Microsoft.VisualBasic.Core.dll", *framework(args.runtime)]
    deps = [item for path in files for item in ("--load", path)]
    entries = {s.entry for s in migration.sites}
    lines = (inputs / "cases.tsv").read_bytes().splitlines(keepends=True)
    selected = [line for line in lines if any(line.startswith((s.replace("::", "\t") + "\t").encode())
                                               for s in entries)]
    require(len(selected) == len(entries), "missing Sign entry")
    out.mkdir(parents=True)
    cases = out / "cases.tsv"
    cases.write_bytes(b"".join(selected))
    stages = {"baseline": args.baseline, "prefer": args.prefer, "removed": args.removed}
    paths = [image, cases, *files, *(folder / name for folder in stages.values()
                                   for name in ("priority_plain.exe", "bcl_audit_host.exe"))]
    hashes = {path: digest(path) for path in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    base, prior = capture(stages["baseline"], out / "baseline", deps, image, cases, len(entries))
    for label in ("prefer", "removed"):
        changed, events = capture(stages[label], out / label, deps, image, cases, len(entries))
        counts = migration.compare(base, changed, prior, events)
        delta = migration.changes(counts)
        require(sum(int(r["events"]) for r in delta) == len(events) - len(prior), "wrong event delta")
        print("PASS", label, counts.total(), "Sign visits", len(base), "dispatches", len(prior),
              "prior events", len(events) - len(prior), "added", sum(int(r["throws"]) for r in delta),
              "throws", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "changed Sign input")


def main():
    if not any(arg.split("=", 1)[0] in ("--runtime", "--baseline", "--prefer", "--removed") for arg in sys.argv[1:]):
        run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
        return
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("input", "runtime", "baseline", "prefer", "removed", "out"):
        parser.add_argument("--" + flag, required=True, type=Path)
    verify(parser.parse_args())


if __name__ == "__main__":
    main()
