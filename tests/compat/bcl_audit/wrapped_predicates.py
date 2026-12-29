"""Capture all fixed classification sites twice, then check for real IL dispatch."""
import argparse
from pathlib import Path
from priority_float_signs import capture
from priority_replay import digest, require, signed
from scalar_cases import framework

INTEROP = "bde2bb33524a73e2964cd47ddf753150d685b31ebb1c4779e66ca426b2b419bf"
BASIC = "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d"
ENTRIES = ["Math24Cases::Classify", "Math28Cases::HalfMidpoints", "Math28Cases::RealLimits",
           "NativeFloat25Cases::Adjacent", "NativeFloat25Cases::Classification"]


def probe(hosts, runtime, inputs, out):
    out.mkdir(parents=True)
    for name, value in signed.INPUTS.items():
        require(digest(inputs / name) == value, "wrong Priority input")
    cases = out / "cases.tsv"
    targets = tuple(entry.replace("::", "\t").encode() + b"\t" for entry in ENTRIES)
    rows = [row for row in (inputs / "cases.tsv").read_bytes().splitlines(keepends=True) if row.startswith(targets)]
    require(len(rows) == len(targets), "wrong entries")
    cases.write_bytes(b"".join(rows))
    vb = runtime / "Microsoft.VisualBasic.Core.dll"
    interop = runtime / "System.Runtime.InteropServices.dll"
    require(digest(vb) == BASIC and digest(interop) == INTEROP, "wrong framework")
    files = [vb, *framework(runtime)]
    images = [inputs / "Priority.dll", cases, interop, *files, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in images}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    summaries = []
    for name, deps in (("fixed", files), ("facade", [interop, *files])):
        routes, events = capture(hosts, out / name, [a for f in deps for a in ("--load", f)],
                                 inputs / "Priority.dll", cases, len(targets))
        half = sum(row.startswith(b"System.Half::Is") for row in routes)
        native = sum(row.startswith(b"System.Runtime.InteropServices.NFloat::Is") for row in routes)
        print(name, len(routes), "dispatches", len(events), "events", half, "Half roots", native, "NFloat roots", flush=True)
        summaries.append((half, native))
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed")
    require(summaries == [(70, 0), (70, 65)], "public predicate IL roots are missing")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for option in ("hosts", "runtime", "input", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    probe(args.hosts, args.runtime, args.input, args.out)
