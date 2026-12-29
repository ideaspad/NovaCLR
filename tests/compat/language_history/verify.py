"""Run the Microsoft reference first, then compare the C11 host on the same images."""

import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from reference import HERE, check_lowering, digest, expected, generate


SPEC = importlib.util.spec_from_file_location("language_host", HERE.parent / "language_host/verify.py")
host_checks = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(host_checks)
MISSING = "MissingHistory"


def compare(values, tokens, text):
    rows = host_checks.rows(text)
    if list(rows) != [*values, MISSING]:
        raise ValueError("Incomplete, duplicate or reordered historical cases")
    rejected = rows[MISSING] == ["resolve", "4", "", "resolve: no unique match for the complete signature"]
    entries = {name: [str(value)] for name, value in values.items()}
    policies = {name: ["pass"] for name in values}
    identities = {name: f"0x{tokens[name]:08X}" for name in values}
    calls = "\n".join(text.splitlines()[:-1])
    matrix, counts, matched = host_checks.compare(entries, policies, identities, calls, strict=True)
    return matrix, counts, rejected, matched and rejected


def run(host, out):
    print("TASK-050 history output", out, flush=True)
    # Pin one statically linked client for all processes even when another
    # build replaces the original executable during the reference compilation.
    original_sha = digest(host)
    host = Path(shutil.copy2(host, out / host.name))
    if digest(host) != original_sha:
        raise ValueError("Host changed while being copied")
    build, reports = generate(out)
    report = {
        "executor": "NovaCLR public C ABI v1", "backend": "interpreter",
        "reference": "Microsoft .NET", "git_head": host_checks.revision(),
        "host_sha256": digest(host), "accepted": True, **build, "assemblies": [],
    }
    aggregate = []
    passed = 0
    for (version, config), (oracle, tokens) in reports.items():
        folder = out / version / config
        image = folder / "History.dll"
        raw = folder / "host.tsv"
        names = list(expected(version))
        with raw.open("xb") as stream:
            subprocess.run([host, image, *names, MISSING], cwd=folder, stdout=stream,
                           check=True, timeout=90)
        if digest(image) != oracle["sha256"].lower() or digest(host) != report["host_sha256"]:
            raise ValueError("DLL or host changed during comparison")
        values = {name: oracle["results"][name] for name in names}
        matrix, counts, rejected, accepted = compare(values, tokens, raw.read_text(encoding="utf-8"))
        header, *rows = matrix.splitlines()
        if not aggregate:
            aggregate.append("language\tconfig\t" + header)
        aggregate.extend(f"{version}\t{config}\t{line}" for line in rows)
        report["assemblies"].append({
            "language": version, "config": config, "image_sha256": digest(image),
            "mvid": oracle["mvid"], "runtime": oracle["runtime"], "architecture": oracle["architecture"],
            "reference_sha256": digest(folder / "reference.json"), "host_output_sha256": digest(raw),
            "group_references": check_lowering(oracle, version),
            "counts": counts, "missing_refused": rejected, "accepted": accepted,
        })
        report["accepted"] &= accepted
        passed += counts["passed"]
        print(version, config, dict(counts), "missing refused", rejected, flush=True)
    report["passed"] = passed
    matrix = ("\n".join(aggregate) + "\n").replace("\t\n", "\t-\n")
    (out / "matrix.tsv").write_text(matrix, encoding="utf-8", newline="\n")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("TASK-050 history passed", passed, "accepted", report["accepted"])
    return 0 if report["accepted"] else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--new-run", action="store_true", help="Allocate a unique child directory")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=args.new_run)
    if args.new_run:
        out = Path(tempfile.mkdtemp(prefix="history-", dir=out))
    return run(args.host.resolve(strict=True), out)


if __name__ == "__main__":
    raise SystemExit(main())
