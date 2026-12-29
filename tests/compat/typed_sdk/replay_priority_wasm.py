"""Read-only replay of the x64 Windows and x86/explicit-LF Node priority comparison."""

import argparse
import json
from pathlib import Path

from check_pair import require
from priority_framework import verify_framework
from priority_wasm import INPUTS, SOURCE, X86_HOST, check_copies, expected, platform_diagnostics
from priority_timers import TIMER, WAIT, report_counts, web_flags, web_stdout
from wasm import digest


def validate_output(actual, wanted, name):
    stdout, stderr = actual
    lines, errors = wanted
    require(stdout == lines, name + " stdout")
    require(stderr == errors, name + " stderr")


def controls(stdout, stderr):
    yield stdout[:-1], stderr
    yield stdout[1:], stderr
    yield [*stdout, stdout[-1]], stderr
    yield stdout, [*stderr, "unexpected"]
    if stderr:
        yield stdout, stderr[:-1]
    for i, row in enumerate(stderr):
        if not row.endswith(" status=5"):
            continue
        if row.startswith(TIMER):
            yield stdout, stderr[:i] + stderr[i + 2:]
            yield stdout, stderr[:i] + stderr[i:i + 2] + stderr[i:]
            for j, old, new in ((i, " status=5", " status=0"),
                                (i, "actual=", "actual=1"),
                                (i + 1, "IL_", "IL_0"),
                                (i + 1, WAIT, "unknown")):
                require(old in stderr[j], "missing timed-wait detail")
                changed = stderr.copy()
                changed[j] = changed[j].replace(old, new)
                yield stdout, changed
            continue
        for j, old, new in ((i, " status=5", " status=0"),
                            (i, "actual=-2147483648", "actual=0"),
                            (i + 1, "IL_0007", "IL_0008"),
                            (i + 1, "unbound external method", "unknown")):
            require(old in stderr[j], "missing unsupported-call detail")
            changed = stderr.copy()
            changed[j] = changed[j].replace(old, new)
            yield stdout, changed


def check_stream(out, name, lines, diagnostics):
    wanted = (web_stdout(lines, diagnostics, INPUTS), diagnostics)
    actual = [(out / (name + ext)).read_text(encoding="utf-8").splitlines()
              for ext in (".txt", ".err")]
    validate_output(actual, wanted, name)
    rejected = 0
    for changed in controls(*actual):
        try:
            validate_output(changed, wanted, name)
        except ValueError:
            rejected += 1
        else:
            raise ValueError("accepted changed " + name)
    return rejected


def replay(out, sha256, paired_sha256, priority):
    require(digest(out / "summary.json") == sha256, "priority digest")
    record = json.loads((out / "summary.json").read_bytes())
    require(record["paired_summary_sha256"] == paired_sha256, "paired build")
    require(record["x86_host_sha256"] == X86_HOST, "x86 host")
    verify_framework(out, record)
    require(record["target_reference"] == "Microsoft .NET 10.0.14 Windows x86 with explicit LF",
            "reference")
    files = {"Priority.dll", "cases.tsv", "lf/Priority.dll", "lf.tsv", "x86.tsv", "x86-lf.tsv",
             "client.c", "client.js", "client.exe", "client.wasm"}
    streams = ("windows", "wasm", "wasm-x86", "wasm-lf")
    files.update(name + ext for name in streams for ext in (".txt", ".err"))
    require(set(record["sha256"]) == files, "priority files")
    for file in files:
        require(digest(out / file) == record["sha256"][file], file)
    require(digest(SOURCE / "consumer.c") == record["sha256"]["client.c"], "client source")
    for file in ("Priority.dll", "cases.tsv"):
        require(digest(priority / file) == record["sha256"][file], "independent " + file)
    check_copies(out, True)
    count = len((out / "cases.tsv").read_bytes().splitlines())
    rows = count * len(INPUTS)
    require(count == record["methods"] and rows == record["rows"], "method count")
    lines, raw, narrow = expected(out, count, True)
    require(record["windows_vs_windows"] == "matched", "Windows status")
    require(record["wasm_vs_windows_differences"] == raw, "x64 differences")
    require(record["wasm_vs_x86_differences"] == narrow, "x86 differences")
    unsupported = platform_diagnostics(out, lines, [])
    if unsupported:
        require(record["complete_match"] is False and record["release_approval"] is None,
                "incomplete comparison")
        require(record["wasm_vs_explicit_lf"] == "partial", "LF status")
        if web_flags(out):
            counts = [report_counts((out / (name + ".err")).read_text().splitlines()) for name in streams[1:]]
            require(record["web_counts"] == counts, "Web counts")
            require(record["web_target_diagnostics"] == (out / "wasm-lf.err").read_text().splitlines(),
                    "Web target diagnostics")
            matched = rows - counts[-1]["differences"] - counts[-1]["unsupported"]
        else:
            require(record["unsupported_windows_options_diagnostics"] == unsupported, "WindowsOptions status")
            matched = rows - len(INPUTS)
        require(record["unsupported_windows_options_rows_per_run"] == len(INPUTS)
                and record["matched_x86_lf"] == matched, "LF count")
    else:
        require(record["wasm_vs_explicit_lf"] == "matched", "LF status")
    rejected = 0
    for name, differences in zip(streams, ([], raw, narrow, []), strict=True):
        observed = (out / (name + ".err")).read_text(encoding="utf-8").splitlines()
        diagnostics = [] if name == "windows" else platform_diagnostics(out, lines, differences, observed=observed)
        rejected += check_stream(out, name, lines, diagnostics)
        denied = sum(line.endswith(" status=5") for line in diagnostics)
        changed = report_counts(diagnostics)["differences"]
        print(name, "matched", rows - changed - denied, "of", rows,
              "differences", changed, "unsupported", denied)
    print("Rejected", rejected, "output mutations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--paired-sha256", required=True)
    parser.add_argument("--priority", type=Path, required=True)
    args = parser.parse_args()
    replay(args.out, args.sha256.lower(), args.paired_sha256.lower(), args.priority)
