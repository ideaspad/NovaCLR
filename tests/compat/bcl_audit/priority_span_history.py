"""Reconcile batches 19–26 of the frozen Windows x64 .NET 10.0.14 Priority audit.

From the checkout root with Python 3.11+ and SDK 10.0.403 run
  python -B tests/compat/bcl_audit/priority_span_history.py --input PRIOR
      --captures CAP18 CAP19 CAP20 CAP21 CAP22 CAP23 CAP24 CAP25 CAP26
      --ledgers LED18 LED19 LED20 LED21 LED22 LED23 LED24 LED25 LED26 --out NEW

PRIOR holds Priority.dll, cases.tsv and trace.tsv. Supply complete original
capture and ledger directories in chronological order. The .NET tool reads
metadata only. No runtime, historical table or verifier is modified. The new
directory contains separate corrected tables. Retain the original ledgers as
inputs to their existing migration verifiers. Add --replay to also re-run each
legacy verifier's full transition and projection. With --replay, --ledgers LED18
alone suffices to rebuild 19–26 in private scratch space. Errors exit nonzero.

--verify REPORT checks archived corrected tables only. The large sites.csv
and the eight numbered ledgers are optional in a compact copy. Its manifest
is pinned separately from the unmodified historical manifests.
"""
import argparse
from collections import Counter, defaultdict
import csv
from hashlib import sha256
import importlib
from pathlib import Path
import re
import tempfile

import priority_closed_calls as closed
from priority_extrema import check_capture
from priority_readonly import ARCHIVE_SHA, LENGTH, RO, RW, digest, ledger, require, rows, signed


BATCHES = ("extrema", "readonly", "bit_operations", "number", "int_magnitude",
           "magnitude", "readonly_remaining", "whitespace", "decimal_sign")
# The next migration's baseline pins each prior pair. Batch 26 was independently
# captured before the batch-27 float steps migration.
LAST = ("c10eb42829dfe0adb2544d3746e199b100f1e71197586eb0023ffa949ea1e1dc",
        "72dda8b6160047c445291cec96acd6f1f1c1741628faa8dd5e9751c912494406")
# The compact manifest protects the reported projections. It is never a
# replacement for validating physical dispatches and original IL frames.
REPORT_SHA = "339a2d8c8070af4f22f55b4cf277d67f59da70a624b20e0a6712084df15c6ecc"
# Historical Builtin numbers match the 306 names pinned by report.check_builtin.
# Do not reinterpret old bytes with today's enum.
HANDLERS = {
    "10006": "SpanItem", "10007": "SpanLength", "10016": "SpanSlice", "10017": "SpanIsEmpty",
    "10087": "Binary", "10094": "CharSpan", "100AB": "SpanSplit", "100AC": "ReferenceSpan",
    "100DB": "TaskSpan", "10109": "MemoryStatistics", "10114": "SingleBuffer",
}
FIELDS = ("NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN")
MEASURES = ("member_refs", "physical_sites", "entry_sites", "native", "returns", "unwinds", "handlers")
REPORTS = {
    "corrections": ("batch", "token", "type", "member", "signature", "old_before", "old_after",
                    "old_handlers", "before", "after", *MEASURES),
    "instances": ("batch", "token", "target", "element", "member_ref", "route", *MEASURES),
    "sites": ("batch", "token", "element", "caller", "site", "opcode", "member_ref", "entry", "method",
              "binding", "dispatch", "operand",
              "outcome", "handler", "first_dispatch_line", "visits"),
    "nested": ("batch", "caller_image", "caller", "il", "operand", "target_image", "token", "target", "enters"),
    "ledgers": ("batch", "declarations_sha256", "changes_sha256", "by_task_sha256"),
    "totals": ("batch", "task", "declared", *("old_" + k for k in FIELDS), *FIELDS),
    "sources": ("batch", "audit_sha256", "managed_sha256", "declarations_sha256", "changes_sha256",
                "by_task_sha256", "sites_sha256", "caller_sha256", "trace_sha256", "cases_sha256", "host_log_sha256"),
}


def select(table):
    result = {}
    for row in table:
        if (row["module"] == closed.CORE and row["type"] in (RO, RW) and
                row["name"] in ("Item", "Length", "IsEmpty", "Slice")):
            token = row["tokens"]
            require(row["task"] == "TASK-031" and token not in result, "duplicate or misplaced declaration")
            result[token] = row
    require(len(result) == 10 and LENGTH in result, "incomplete Span declarations")
    return result


def transitions(prior, current):
    """Permit only a native-to-IL move, preserving visits and previous IL outcomes."""
    require(len(prior.sequence) == len(current.sequence), "changed closed site visit count")
    moved = defaultdict(Counter)
    for (line, site, old), (position, actual, new) in zip(prior.sequence, current.sequence, strict=True):
        require((line, site) == (position, actual), f"closed call reordered at {line}")
        if old != new:
            require(old.handler and not new.handler, f"unexpected dispatch change at {line}")
            moved[site.token][new.outcome] += 1
    return dict(moved)


def check_transitions(prior, current, changes):
    moved = transitions(prior, current)
    tokens = current.by_token()
    expected = {}
    for row in changes:
        token = row["tokens"]
        if row["module"] == closed.CORE and token in tokens:
            require(token not in expected, "duplicate migration target")
            expected[token] = Counter({"return": int(row["returns"]), "unwind": int(row["unwinds"])})
            require(expected[token].total() == int(row["direct"]), "inconsistent direct count")
    require(moved == expected, "observed migration disagrees with historical change table")


def correct(row, before, after):
    token = row["tokens"]
    if row["module"] != closed.CORE or token not in after:
        return row
    prior, observed = before[token], after[token]
    updated = dict(row, before=prior.route, after=observed.route, handler_ids=observed.handlers)
    if "prior_handler" in updated:
        updated["prior_handler"] = prior.handlers
    return updated


def by_task(table):
    tasks = defaultdict(Counter)
    for row in table:
        require(row["after"] in FIELDS and row["task"] != "TOTAL", "unexpected ledger category")
        tasks[row["task"]][row["after"]] += 1
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return [{"task": task, "declared": str(counts.total()), **{k: str(counts[k]) for k in FIELDS}}
            for task, counts in sorted(tasks.items())]


def measure(summary):
    return (len(summary.members), len(summary.physical), len(summary.entries),
            summary.native, summary.returns, summary.unwinds, summary.handlers)


def details(report, batch, observed):
    for (token, target, element, raw), s in sorted(observed.grouped(
            lambda site: (site.token, site.target, site.element, site.trace[3])).items()):
        report["instances"].append((batch, token, target, element, raw, s.route, *measure(s)))
    for site, visits in sorted(observed.visits.items()):
        for route, count in sorted(visits.items()):
            report["sites"].append((batch, site.token, site.element, *site.trace, site.binding,
                                    route.code, route.operand, route.outcome, route.handler,
                                    observed.first[site, route], count))
    for key, count in sorted(observed.nested.items()):
        report["nested"].append((batch, *key, count))


def manifest(folder):
    with (folder / "outputs.sha256").open("x", encoding="ascii", newline="\n") as output:
        for path in sorted(folder.glob("*.csv")):
            print(digest(path), path.name, sep="  ", file=output)


def project(folder, batch, original, prior, current, report, definitions):
    table = list(rows(original / "declarations.csv"))
    changes = list(rows(original / "changes.csv"))
    check_transitions(prior, current, changes)
    before, after = prior.by_token(), current.by_token()
    # These ten declarations all have direct witnesses for their complete
    # route sets. Stop if a future child would add a route absent from them.
    for data, direct in ((prior, before), (current, after)):
        require(data.declaration_routes() == {k: s.route for k, s in direct.items()},
                "nested-only declaration route requires review")
    archived = select(table)
    require({k: closed.identity(v) for k, v in archived.items()} == definitions, "declaration identity drift")
    for token, row in sorted(archived.items()):
        s = after[token]
        report["corrections"].append((batch, token, row["type"], row["name"], row["signature"],
                                      row["before"], row["after"], row["handler_ids"],
                                      before[token].route, s.route, *measure(s)))
    old = by_task(table)
    require(old == list(rows(original / "by-task.csv")), "old task totals disagree with declarations")
    updated = [correct(row, before, after) for row in table]
    tasks = by_task(updated)
    for prior_task, task in zip(old, tasks, strict=True):
        require((prior_task["task"], prior_task["declared"]) == (task["task"], task["declared"]),
                "task denominator changed")
        if task["task"] in ("TOTAL", "TASK-031"):
            report["totals"].append((batch, task["task"], task["declared"],
                                     *(prior_task[k] for k in FIELDS), *(task[k] for k in FIELDS)))
        else:
            require(prior_task == task, "unrelated declaration category changed")
    folder.mkdir()
    ledger.write(folder / "declarations.csv", list(table[0]), updated)
    ledger.write(folder / "changes.csv", list(changes[0]), (correct(r, before, after) for r in changes))
    ledger.write(folder / "by-task.csv", list(tasks[0]), tasks)
    manifest(folder)
    report["ledgers"].append((batch, *(digest(folder / name) for name in
                                         ("declarations.csv", "changes.csv", "by-task.csv"))))
    details(report, batch, current)


def checked(stream, expected, label):
    # Hash exactly the bytes consumed by the replay, never a second file read.
    stamp = sha256()
    for line in stream:
        stamp.update(line)
        yield line
    require(stamp.hexdigest() == expected, f"wrong {label} digest")


def evaluate(capture, expected, sites):
    check_capture(capture)
    with (capture / "audit.tsv").open("rb", buffering=1024 * 1024) as audit, \
            (capture / "managed.tsv").open("rb", buffering=1024 * 1024) as managed:
        return closed.observe(checked(audit, expected[0], "audit.tsv"),
                              checked(managed, expected[1], "managed.tsv"), sites, HANDLERS)


def historical_pairs(modules):
    """Reject unfinished or disjoint migration scripts before any large replay."""
    pairs = []
    for previous, current in zip(modules, modules[1:]):
        require(current.INDEX == previous.OUTPUTS["declarations.csv"],
                f"broken declaration history before {current.__name__}")
        pair = current.AUDIT, current.MANAGED
        require(all(re.fullmatch("[0-9a-f]{64}", value) for value in pair),
                f"missing historical capture hashes in {current.__name__}")
        pairs.append(pair)
    return [*pairs, LAST]


def run(inputs, captures, ledgers, out, replay=False):
    require(not out.exists(), "output already exists")
    require(len(captures) == len(BATCHES) and (len(ledgers) == len(BATCHES) or replay and len(ledgers) == 1),
            "supply batches 18 through 26 in order or --replay with only the batch-18 ledger")
    modules = [importlib.import_module("priority_" + name) for name in BATCHES]
    targets = historical_pairs(modules)
    originals = list(ledgers)
    report = {key: [] for key in REPORTS}
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        temp = Path(scratch)
        result = temp / "report"
        result.mkdir()
        for i, (module, capture, hashes) in enumerate(zip(modules, captures, targets, strict=True)):
            batch = i + 18
            # Existing checks and byte digests stay intact. A corrected table
            # must never be passed off as an original input to a later batch.
            if i and replay:
                original_result = temp / ("original-" + str(batch))
                original_result.mkdir()
                delta = module.replay(inputs, captures[i - 1], capture)
                module.project(originals[i - 1] / "declarations.csv", delta, original_result)
                if i == len(originals):
                    originals.append(original_result)
                else:
                    module.verify(original_result)
            source = originals[i]
            module.verify(source)
            expected = module.OUTPUTS
            require(digest(source / "declarations.csv") == expected["declarations.csv"],
                    f"missing or changed full batch {batch} declarations")
            if not i:
                original = select(rows(source / "declarations.csv"))
                definitions = {k: closed.identity(v) for k, v in original.items()}
                sites = closed.inventory(inputs, original, temp / "reader")
            observed = evaluate(capture, hashes, sites)
            report["sources"].append((batch, *hashes, expected["declarations.csv"], expected["changes.csv"],
                                      expected["by-task.csv"], ARCHIVE_SHA, signed.IMAGE,
                                      signed.INPUTS["trace.tsv"], signed.INPUTS["cases.tsv"], signed.RESULT))
            if i:
                project(result / str(batch), batch, source, prior, observed, report, definitions)
            prior = observed
            s = observed.by_token()[LENGTH]
            print(f"batch {batch} verified, ReadOnlySpan.Length {s.route}, "
                  f"{s.native} native, {s.returns} returns, {s.unwinds} unwinds", flush=True)
        for key, fields in REPORTS.items():
            with (result / (key + ".csv")).open("x", encoding="utf-8", newline="") as stream:
                writer = csv.writer(stream, lineterminator="\n")
                writer.writerow(fields)
                for record in report[key]:
                    require(len(fields) == len(record), f"wrong {key} report shape")
                    writer.writerow(record)
        manifest(result)
        verify(result)
        result.rename(out)


def verify(folder):
    """Validate published bytes, without claiming to have replayed any hosts."""
    manifest_path = folder / "outputs.sha256"
    require(digest(manifest_path) == REPORT_SHA, "wrong Span history manifest")
    records = manifest_path.read_text(encoding="ascii").splitlines()
    require(len(records) == len(REPORTS), "incomplete manifest")
    for name, line in zip(sorted(REPORTS), records, strict=True):
        stamp, file = line.split("  ")
        require(file == name + ".csv", "unexpected table name")
        path = folder / file
        if name != "sites" or path.exists():
            require(digest(path) == stamp, f"wrong {file} digest")
    for row in rows(folder / "ledgers.csv"):
        path = folder / row["batch"]
        if not path.exists():
            continue
        expected = {"by-task.csv": row["by_task_sha256"], "changes.csv": row["changes_sha256"],
                    "declarations.csv": row["declarations_sha256"]}
        lines = [f"{stamp}  {name}" for name, stamp in expected.items()]
        require((path / "outputs.sha256").read_text(encoding="ascii").splitlines() == lines,
                "invalid corrected ledger manifest")
        for name, stamp in expected.items():
            require(digest(path / name) == stamp, f"wrong corrected {name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path)
    parser.add_argument("--captures", type=Path, nargs=len(BATCHES))
    parser.add_argument("--ledgers", type=Path, nargs="+")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--verify", type=Path)
    parser.add_argument("--replay", action="store_true")
    args = parser.parse_args()
    required = args.input, args.captures, args.ledgers, args.out
    if args.verify:
        if any(required) or args.replay:
            parser.error("--verify is a separate mode")
        verify(args.verify)
        print("PASS archived Span correction tables")
    else:
        if not all(required):
            parser.error("supply --input, --captures, --ledgers and --out")
        run(*required, replay=args.replay)
