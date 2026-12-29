"""python -B verify.py LANGUAGE_HOST NEW_OUT [--strict]

Run Microsoft references first, then compare the same DLLs via NovaCLR ABI v1.
See README.txt. Nonzero exit on malformed input, regressions or strict gaps.
"""

import argparse
from collections import Counter
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile

from reference import HERE, ORIGINAL, digest, generate


# Reuse TASK-014's parser and strict classification, including the exact
# module, method, signature rejection, token and untouched output checks.
SPEC = importlib.util.spec_from_file_location("language_host", HERE.parent / "language_host/verify.py")
host_checks = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(host_checks)


def policy_for(config, variant, key, baseline):
    policy = baseline[key]
    if policy == ["pass"]:
        return policy
    # These Debug bodies retain reference locals before the first opcode.
    if config == "Debug" and key in ("SpanWritable", "LambdaModifiers"):
        return ["IL_0000", "unsupported method, sections or locals"]
    # ldc.i4.s -16 is one byte longer than ldc.i4.8 before newobj.
    if key == "PartialConstructor" and variant in ("changed", "combined"):
        return ["IL_0002", "unsupported IL opcode"]
    return policy


def compare(config, variant, entries, raw, baseline, strict):
    renamed = variant in ("renamed", "combined")
    expected = {name: [str(value)] for name, _, value in entries.values()}
    tokens = {name: f"0x{token:08X}" for name, token, _ in entries.values()}
    policies = {name: policy_for(config, variant, key, baseline)
                for key, (name, _, _) in entries.items()}
    rows = host_checks.rows(raw)
    order = [*expected, *(entries if renamed else ())]
    if list(rows) != order or len(set(order)) != len(order):
        raise ValueError("Missing, overlapping or reordered host rows")
    lines = raw.splitlines()
    matrix, counts, accepted = host_checks.compare(
        expected, policies, tokens, "\n".join(lines[:len(entries)]), strict)
    renamed_only = []
    if renamed:
        for name in entries:
            stage, status, value, reason = rows[name]
            if (stage, status, value) != ("resolve", "4", "") or not reason.startswith("resolve: "):
                raise ValueError(f"{name}: old name did not fail resolution cleanly")
            renamed_only.append(name)
    return matrix, counts, accepted, renamed_only


def lost_coverage(successes):
    # Even before a newly implemented feature is promoted in TASK-014, its
    # original-case pass must transfer to the other inputs in the same build.
    return {f"{config}/{variant}": sorted(lost)
            for (config, variant), passed in successes.items()
            if (lost := successes[config, "original"] - passed)}


def run(host, out, strict):
    print("TASK-050 output", out, flush=True)
    sdk, cases = generate(out)
    baseline = host_checks.rows(host_checks.BASELINE.read_text(encoding="utf-8"))
    if baseline.keys() != ORIGINAL.keys():
        raise ValueError("Incomplete original policy")
    report = {
        "executor": "NovaCLR public C ABI v1", "backend": "interpreter",
        "reference": "Microsoft .NET", "sdk": sdk, "git_head": host_checks.revision(),
        "host_sha256": digest(host), "strict": strict, "accepted": True, "assemblies": [],
        "policy_sha256": digest(host_checks.BASELINE),
    }
    total = Counter()
    successes = {}
    all_rows = []
    for (config, variant), entries in cases.items():
        folder = out / variant / config
        image = folder / "CSharp14.dll"
        oracle = folder / "reference.json"
        reference = json.loads(oracle.read_text(encoding="utf-8"))
        names = [name for name, _, _ in entries.values()]
        if variant in ("renamed", "combined"):
            names.extend(entries)
        raw = folder / "host.tsv"
        with raw.open("xb") as stream:
            subprocess.run([host, image, *names], cwd=folder, stdout=stream, check=True, timeout=90)
        if digest(image) != reference["sha256"].lower() or digest(host) != report["host_sha256"]:
            raise ValueError("DLL or host changed during comparison")
        matrix, counts, accepted, refused = compare(
            config, variant, entries, raw.read_text(encoding="utf-8"), baseline, strict)
        (folder / "matrix.tsv").write_text(matrix, encoding="utf-8", newline="\n")
        header, *data = matrix.splitlines()
        outcome = header.split("\t").index("outcome")
        successes[config, variant] = {
            key for key, line in zip(entries, data, strict=True)
            if line.split("\t")[outcome] in ("passed", "new-pass")
        }
        if not all_rows:
            all_rows.append("config\tvariant\toriginal\t" + header)
        all_rows.extend(f"{config}\t{variant}\t{key}\t{line}"
                        for key, line in zip(entries, data, strict=True))
        total.update(counts)
        report["accepted"] &= accepted
        report["assemblies"].append({
            "config": config, "variant": variant, "image_sha256": digest(image),
            "mvid": reference["mvid"], "reference_sha256": digest(oracle),
            "runtime": reference["runtime"], "architecture": reference["architecture"],
            "counts": counts, "old_names_refused": refused, "accepted": accepted,
        })
        print(config, variant, dict(counts), "old names refused", len(refused), flush=True)
    report["counts"] = total
    report["lost_coverage"] = lost_coverage(successes)
    if report["lost_coverage"]:
        report["accepted"] = False
        print("Original successes missing on variants", report["lost_coverage"])
    # Render absent diagnostics explicitly in the aggregate archival table.
    aggregate = "\n".join(all_rows) + "\n"
    (out / "matrix.tsv").write_text(aggregate.replace("\t\n", "\t-\n"),
                                    encoding="utf-8", newline="\n")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("TASK-050", dict(total), "strict", strict, "accepted", report["accepted"])
    return 0 if report["accepted"] else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--strict", action="store_true", help="Require all methods to execute correctly")
    parser.add_argument("--new-run", action="store_true", help="Allocate a unique child directory")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=args.new_run)
    if args.new_run:
        out = Path(tempfile.mkdtemp(prefix="variants-", dir=out))
    return run(args.host.resolve(strict=True), out, args.strict)


if __name__ == "__main__":
    raise SystemExit(main())
