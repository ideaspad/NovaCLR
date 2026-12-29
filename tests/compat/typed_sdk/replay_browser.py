"""Validate a recorded browser run and its negative controls without launching executables."""

import argparse
from copy import deepcopy
import json
from pathlib import Path

from check_pair import require
from priority_browser import (FILES, INPUTS, digest, expected, expected_runs, framework_files,
                              validate, windows_rows)
from priority_wasm import CLOCK, WINDOWS_OPTIONS
from priority_timers import report_counts


def mutations(report):
    for key, value in (("wasm", ""), ("userAgent", "")):
        copy = deepcopy(report)
        copy[key] = value
        yield copy
    for key, value in (("status", 0), ("exit", 0), ("table", "cases.tsv"),
                       ("err", []), ("total", ""), ("stdout", "")):
        copy = deepcopy(report)
        copy["runs"][-1][key] = value
        yield copy
    for index in range(3):
        copy = deepcopy(report)
        copy["runs"][index]["err"].pop()
        yield copy
    copy = deepcopy(report)
    copy["runs"].reverse()
    yield copy
    copy = deepcopy(report)
    agent = copy["userAgent"]
    copy["userAgent"] = agent.partition(" Edg/")[0] if " Edg/" in agent else agent + " Edg/1"
    yield copy


def framework_mutations(report):
    for index, row in enumerate(report["runs"]):
        argv = row["argv"]
        missing = deepcopy(report)
        del missing["runs"][index]["argv"]
        yield missing
        for changed in (argv[2:], [argv[0], argv[1].replace("/win-x86/", "/win-x64/"), *argv[2:]],
                        [*argv[2:4], *argv[:2], *argv[4:]]):
            copy = deepcopy(report)
            copy["runs"][index]["argv"] = changed
            yield copy


def refusal_mutations(report, method, reason):
    changes = ((0, "status=5", "status=0"), (0, "actual=-2147483648", "actual=0"),
               (1, "IL_0007", "IL_0029"), (1, reason, "unexpected success"))
    for number, run in enumerate(report["runs"]):
        errors = run["err"]
        indexes = [i for i, line in enumerate(errors) if line.startswith(method + " input=")]
        require(len(indexes) == len(INPUTS), method + " rows")
        for i, x in zip(indexes, INPUTS):
            require(f"input={x} " in errors[i], method + " input order")
            for offset, old, replacement in changes:
                require(old in errors[i + offset], "missing control " + old)
                copy = deepcopy(report)
                copy["runs"][number]["err"][i + offset] = errors[i + offset].replace(old, replacement)
                yield copy


def replay(out, sha256, pair, priority_sha256):
    require(digest(out / "summary.json") == sha256, "web report")
    require(digest(pair / "summary.json") == priority_sha256, "paired inputs")
    summary = json.loads((out / "summary.json").read_bytes())
    previous = json.loads((pair / "summary.json").read_bytes())
    require(summary["priority_sha256"] == priority_sha256, "previous run")
    require(summary["paired_sha256"] == previous["paired_summary_sha256"], "base run")
    require(summary["complete_match"] is False and summary["release_approval"] is None, "scope")
    require(summary["methods"] == previous["methods"] and
            summary["rows"] == previous["rows"] == len(INPUTS) * previous["methods"], "counts")
    for name in (*FILES, "lf.tsv"):
        require(digest(pair / name) == previous["sha256"][name], name)
    for name in FILES:
        require(summary["files"][name] == previous["sha256"][name], "paired " + name)
    framework = framework_files(pair, previous)
    require(set(summary["files"]) == {*FILES, *framework, "bundle.js", "bundle.wasm"}, "browser files")
    for name, sha in framework.items():
        require(summary["files"][name] == sha, "paired " + name)
    for name in summary["files"]:
        require(digest(out / name) == summary["files"][name], "browser " + name)
    reference = expected(pair, summary["methods"], True)
    windows = windows_rows(reference)
    runs = expected_runs(reference, pair)
    module = (out / "bundle.wasm").read_bytes()
    require(set(summary["reports"]) == {"chrome.exe", "msedge.exe"}, "browser set")
    for name, record in summary["reports"].items():
        raw = out / (name + ".json")
        require(digest(raw) == record["sha256"], "result " + name)
        result = json.loads(raw.read_bytes())
        validate(result, module, runs, name, framework)
        require(record["user_agent"] == result["userAgent"], "agent")
        differences = [len(reference[1]), len(reference[2]), 0]
        matched = summary["rows"] - len(INPUTS) - windows
        if runs.timing:
            counts = [report_counts(row["err"]) for row in result["runs"]]
            require(record["web_counts"] == counts, "browser counts")
            differences = [c["differences"] for c in counts]
            matched = summary["rows"] - counts[-1]["unsupported"] - counts[-1]["differences"]
        require(record["platform_differences"] == differences, "platform")
        require(record["unsupported_clock_rows_per_run"] == len(INPUTS), "CPU clock")
        require(record.get("unsupported_windows_options_rows_per_run", 0) == windows, "Windows options")
        require(record["matched_x86_lf"] == matched, "match count")
        groups = [("general", mutations(result), 13)]
        if framework:
            groups.append(("framework", framework_mutations(result), 12))
        refusals = [(CLOCK, "process CPU time unavailable")]
        if windows:
            refusals.append((WINDOWS_OPTIONS, "unbound external method"))
        for method, reason in refusals:
            groups.append((method, refusal_mutations(result, method, reason), 3 * len(INPUTS) * 4))
        for label, controls, count in groups:
            rejected = 0
            for changed in controls:
                try:
                    validate(changed, module, runs, name, framework)
                except ValueError:
                    rejected += 1
                else:
                    raise ValueError("browser negative control accepted")
            require(rejected == count, "negative count")
            print(name, "rejected", rejected, label, "mutations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--pair", type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--priority-sha256", required=True)
    args = parser.parse_args()
    replay(args.out, args.sha256, args.pair, args.priority_sha256)
