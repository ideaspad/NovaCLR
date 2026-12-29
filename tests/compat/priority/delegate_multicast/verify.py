"""Compare real .NET 10 multicast IL in both image orders on the supplied NovaCLR hosts."""
import argparse
from collections import Counter
from pathlib import Path
import sys
import tempfile

from fixture import HERE, INPUTS, METHODS, RUNTIME, SDK, Fixture, prepare, require, run
from rejections import check_negative, make_case, variants
from transfers import audit, trace


def exercise(work, hosts, parse_events):
    data = Fixture(work)
    expected = [f"PASS Client::{name} {len(INPUTS)}" for name in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * len(INPUTS)} exceptions=0")
    canonical = None
    managed = None
    for first, second in (("East", "West"), ("West", "East")):
        for mode, exe in hosts.items():
            name = f"{first}-{mode}"
            path = work / (name + "-trace.tsv")
            command = [exe, "--load", first + ".dll", "--load", second + ".dll", "Client.dll", "cases.tsv", path]
            if mode == "audit":
                events = work / (name + "-managed.tsv")
                command.append(events)
            log = run(work, name, *command)
            require(log.splitlines() == expected, f"Unexpected results {name}\n{log}")
            actual = trace(data, path, mode)
            if mode != "plain":
                if canonical is None:
                    canonical = actual
                require(actual == canonical, f"Trace changed with host or load order {name}")
            if mode == "audit":
                ledger, roots = audit(data, events, parse_events, actual)
                if managed is None:
                    managed = ledger
                require(ledger == managed, f"Transfer identity changed with load order {name}")
                print(f"{name} roots={roots} events={dict(Counter(row[-1] for row in ledger))}")
    rejected = published = 0
    for case in variants(data):
        folder, entries = make_case(data, case)
        check_negative(data, folder, entries, case, hosts, parse_events)
        rejected += len(INPUTS)
        if entries[-1] == "Restore":
            published += len(INPUTS)
    print(f"delegate_multicast SDK={SDK} runtime={RUNTIME} hosts={','.join(hosts)} orders=2 "
          f"per_host matched={2 * len(METHODS) * len(INPUTS)} rejected={rejected} recovered={rejected} "
          f"published_before_failure={published} trace_rows_per_order={len(canonical)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True, help="Tracing priority consumer")
    parser.add_argument("--audit", type=Path, help="Additionally verify complete typed audit events")
    parser.add_argument("--audit-tools", type=Path, default=HERE.parents[3] / "tools/compat/bcl_audit")
    parser.add_argument("--cache", type=Path, help="Reuse verified C# build and reference outputs by source digest")
    parser.add_argument("--output", type=Path, help="New directory for DLLs, tables, traces and diagnostic logs")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(), "trace": args.native.resolve()}
    parse_events = None
    if args.audit:
        hosts["audit"] = args.audit.resolve()
        sys.path.insert(0, str(args.audit_tools.resolve()))
        from linked_events import parse_events
    for exe in hosts.values():
        require(exe.is_file(), f"Missing priority consumer {exe}")
    cache = args.cache.resolve() if args.cache else None
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
        prepare(work, cache)
        exercise(work, hosts, parse_events)
    else:
        with tempfile.TemporaryDirectory(prefix="delegate-multicast-") as folder:
            work = Path(folder)
            prepare(work, cache)
            exercise(work, hosts, parse_events)


if __name__ == "__main__":
    main()
