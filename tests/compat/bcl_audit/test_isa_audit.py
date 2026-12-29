"""Exercise audit functions against isolated replacements without touching repository archives."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import json
import shutil

import isa_audit as ia
import verify_boundaries as vb
import isa_pointer_refs as pointer


def verify(args):
    _, phase = vb.reviewed_batch(args.accept / "fresh")
    coverage = vb.check_coverage(args.coverage, phase)
    ia.check_preflight(args.accept, phase)
    probes = args.accept / "probes"
    directory = probes / "isa-pointer/isa_pointer_refs"
    hosts = {"plain": ia.digest(args.hosts / "priority_plain.exe"), "native": ia.digest(args.hosts / "compat_priority.exe")}
    expected = 0
    accepted = []


    def check(name, operation, diagnostic=None):
        nonlocal expected
        expected += 1
        try:
            operation()
        except ValueError as exc:
            ia.require(not diagnostic or diagnostic in str(exc), "unexpected rejection for " + name)
            print("REJECTED", name, str(exc))
            return
        print("ACCEPTED", name)
        accepted.append(name)


    with TemporaryDirectory(dir=args.work) as tmp:
        out = Path(tmp)
        assets = out / "assets"
        shutil.copytree(directory, assets, ignore=shutil.ignore_patterns("bin", "obj", "family"))
        def replay():
            return ia.archive_check(probes, pointer, assets, assets / "run", hosts, coverage)
        baseline, counts = replay()
        ia.require(len(baseline) == 1756 and counts == {"platform": 8588, "range": 192}, "baseline")
        def change(file, bad, label):
            path = assets / file
            good = path.read_bytes()
            ia.require(good != bad, "ineffective control")
            path.write_bytes(bad)
            try:
                check(label, replay)
            finally:
                path.write_bytes(good)
        summary = json.loads((directory / "run/summary.json").read_bytes())
        for k, v in {"sdk": "10.0.999", "reference": "10.0.13", "worklist": "0" * 64,
                     "methods": 1, "inputs": 0, "DOTNET_EnableHWIntrinsic": "1"}.items():
            change("run/summary.json", json.dumps({**summary, k:v}).encode(), "pointer." + k)
        change("sdk.out", b"10.0.999\n", "pointer.sdk.out")
        change("reference.err", b"oracle error", "pointer.reference.err")
        change("reject/plain.out", b"PASS IsaCases::M0000 5\n", "reject.conflicting_pass")
        change("reject/cases.tsv", (directory / "reference.out").read_bytes().splitlines(keepends=True)[1],
               "reject.wrong_method")
        change("priority/Isa.dll", (probes / "isa-reference/priority/Isa.dll").read_bytes(), "cross_image_isa")
        change("run/raw.tsv", b"", "pointer.blank_trace")
        ia.require(replay() == (baseline, counts), "restore mismatch")
        swapped = {"native": hosts["plain"], "plain": hosts["native"]}
        check("pointer.host_swap", lambda: ia.archive_check(
            probes, pointer, assets, assets / "run", swapped, coverage), "batch host drift")
        bad_report = out / "report"
        bad_report.mkdir()
        data = (args.accept / "fresh/report/summary.json").read_bytes()
        (bad_report / "summary.json").write_bytes(data + b" ")
        check("report.reencoded", lambda: vb.reviewed_batch(out), "wrong batch")
        audit = vb.Instances(args.accept / "fresh/capture/scan.jsonl", args.shapes)
        ledger = list(vb.report.rows(args.accept / "fresh/report/ledger.csv"))
        archive = out / "archive"
        archive.mkdir()
        for name in ("priority-summary.json", "priority-sites.csv", ia.isa_refs.ARCHIVE.name,
                     pointer.ARCHIVE.name):
            shutil.copyfile(coverage / name, archive / name)
        check("coverage.partial", lambda: vb.check_coverage(archive, phase), "incomplete coverage batch")
        check("coverage.swapped", lambda: vb.check_coverage(args.coverage, 7 if phase == 6 else 6), "wrong coverage batch")
        copied = archive / pointer.ARCHIVE.name
        record = json.loads(copied.read_bytes())
        copied.write_text(json.dumps({**record, "native": "9" * 64}), encoding="utf-8")
        check("boundaries.different_host", lambda: vb.isa_history(ledger, audit, out, archive),
              "different historical ISA host batch")

        gate = out / "preflight"
        gate.mkdir()
        original = args.accept / "preflight"
        meta = json.loads((original / "summary.json").read_bytes())
        (gate / "summary.json").write_text(json.dumps({**meta, "reference_pack": "10.0.13"}), encoding="utf8")
        check("preflight.patch", lambda: ia.check_preflight(out, phase), "wrong preflight reference pack")
        rows = (original / "members.csv").read_bytes()
        extra = gate / "members.csv"
        extra.write_bytes(rows + rows.splitlines(keepends=True)[1])
        bad = {**meta, "missing_members_sha256": ia.digest(extra)}
        (gate / "summary.json").write_text(json.dumps(bad), encoding="utf8")
        check("preflight.duplicate", lambda: ia.check_preflight(out, phase), "preflight drift")
        extra.write_bytes(rows)
        check("preflight.swapped", lambda: ia.check_preflight(args.accept, 7 if phase == 6 else 6),
              "wrong preflight SDK batch")
        original_bytes = (original / "summary.json").read_bytes()
        for item in ("lib/novaclr.lib", "include/novaclr.h"):
            sha = meta["installation_sha256"][item].encode("ascii")
            edited = original_bytes.replace(sha, b"9" * 64)
            ia.require(edited != original_bytes, "ineffective SDK control")
            (gate / "summary.json").write_bytes(edited)
            check("preflight." + item, lambda: ia.check_preflight(out, phase), "wrong preflight SDK batch")
        (gate / "summary.json").write_bytes(original_bytes)
        ia.check_preflight(out, phase)
        print("total", expected, "accepted", len(accepted), "rejected", expected - len(accepted))
        if accepted or expected != 22:
            raise ValueError("unexpected accepts: " + ", ".join(accepted))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("accept", "hosts", "shapes", "work"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--coverage", type=Path,
                        help="complete eight-file archive (default: frozen bcl-signed probes)")
    verify(parser.parse_args())
