"""Recheck SDK comparison artifacts offline, without compiling or launching a host."""
import argparse
from pathlib import Path
import sys
import tempfile

from assign import ROOT, digest, require
import priority
import sdk_cross_host as cross
import sdk_distribution as delivery
import sdk_reports
import sdk_sites


def inspect_reports(folder, summary_pin, source, kit, fixture):
    report, sha = sdk_reports.load_record(folder / "summary.json")
    require(sha == summary_pin, "independent summary digest mismatch")
    record = report["delivery"]
    actual = delivery.verify(source, kit,
                             record["consumers"]["installation_sha256"]["installed"][sdk_reports.LIBRARY],
                             record["consumers"]["package"]["package_sha256"], record["archive_sha256"])
    require(record == actual, "original delivery evidence changed")
    require(report["client_sha256"] == digest(cross.CLIENT), "client source changed")
    summary, archive = priority.archived()
    inputs = {"Priority.dll": summary["dll_sha256"], "cases.tsv": summary["cases_sha256"],
              "trace.tsv": summary["trace_sha256"]}
    require(report["fixture_sha256"] == inputs and report["runtime_sha256"] == cross.RUNTIME,
            "managed inputs mismatch")
    for name, pin in inputs.items():
        cross.checked_file(fixture / name, pin)
    rows, names = cross.selected_cases(fixture, summary)
    expected = [n.replace("::", "\t") for n in names]
    entries = cross.checked_file(folder / "entries.tsv", report["entries_sha256"])
    require(entries.read_text(encoding="ascii").splitlines() == expected,
            "entry-only input mismatch")
    require(report["methods"] == len(names) and report["rows_per_run"] == len(names) * priority.SAMPLES,
            "comparison row count mismatch")
    clients = report["sdk_clients"]
    require(len(clients) == 4, "client count mismatch")
    for mode in ("installed", "zip-check"):
        for language, suffix in (("c11", "host.c"), ("cpp17", "host.cpp")):
            label = mode + "-" + language
            build = clients[label]
            prefix = folder / label
            expected = {**record["consumers"]["installation_sha256"][mode], suffix: digest(cross.CLIENT)}
            require(build["inputs_sha256"] == expected, f"{label}: client source or SDK changed")
            cross.checked_file(prefix / "host.exe", build["exe_sha256"])
            for invocation in ("scalar", "batch"):
                path = cross.checked_file(prefix / (invocation + ".tsv"), build[invocation + "_sha256"])
                cross.check_output(path, rows)
                require((prefix / (invocation + ".stderr")).stat().st_size == 0, "stderr not empty")
    comparison = folder / "comparison"
    artifacts = report["comparison"]["artifacts_sha256"]
    require(artifacts == {p.name: digest(p) for p in comparison.iterdir()}, "comparison artifacts changed")
    cross.check_output(comparison / "subset.tsv", rows)
    for host in ("priority_plain", "bcl_audit_host"):
        log = (comparison / (host + ".tsv")).read_text(encoding="utf-8")
        require(priority.check_pass(log) == sorted(names), "plain or audit log mismatch")
        require((comparison / (host + ".stderr")).stat().st_size == 0, "comparison stderr not empty")
    with tempfile.TemporaryDirectory() as temp:
        declarations = Path(temp) / "declarations.csv"
        joined = sdk_sites.verify(comparison, set(names), archive, inputs["Priority.dll"],
                                  cross.RUNTIME["System.Private.CoreLib.dll"], fixture / "trace.tsv", declarations)
        require(digest(declarations) == artifacts["declarations.csv"], "declaration replay mismatch")
        require(all(report["comparison"][k] == v for k, v in joined.items()), "site statistics changed")
    require(sdk_reports.package_inputs(ROOT) == report["comparison_inputs_sha256"],
            "comparison source inputs changed")
    return len(names), len(clients), joined


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "kit", "fixture", "report"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--summary-sha256", required=True, help="independently recorded comparison pin")
    args = parser.parse_args()
    try:
        methods, clients, joined = inspect_reports(args.report, args.summary_sha256, args.source,
                                                  args.kit, args.fixture)
    except delivery.ERRORS as exc:
        print(f"SDK review rejected: {exc}", file=sys.stderr)
        return 1
    print(f"Verified {clients} SDK clients x 2 modes, {methods} wrappers, "
          f"{joined['matched_declarations']} comparison declarations, "
          f"{joined['direct_link_declarations']} with direct linked events")
    return 0


if __name__ == "__main__":
    sys.exit(main())
