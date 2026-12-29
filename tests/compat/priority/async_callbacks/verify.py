"""Verify captured delegates across Task<int> and ValueTask<int> state machine suspension."""
import argparse
from pathlib import Path
import tempfile

from async_trace import check_trace
from fixture import DLL, FX, INPUTS, PENDING, POSITIVE, SDK, digest, prepare, require, run
from rejections import check_failures, check_rejections


def compare(data, hosts, name, entries, pending=False):
    work = data.work
    if pending:
        table = name + ".tsv"
        (work / table).write_text("".join(data.cases[e] + "\n" for e in entries), encoding="ascii")
    else:
        table = "cases.tsv"
    expected = [f"PASS Listeners::{key} {len(INPUTS)}" for key in entries if key not in PENDING]
    expected.append(f"NovaCLR priority methods={len(entries)} rows={len(entries) * len(INPUTS)} exceptions=0")
    canonical = None
    for mode, exe in hosts.items():
        label = name + "-" + mode
        trace = label + "-trace.tsv"
        args = [exe, DLL, table, trace]
        if mode == "audit":
            args.append(label + "-managed.tsv")
        out, err = run(work, label, *args, expected=1 if pending else 0)
        require(out == expected, f"Wrong method results {label} {out} {err}")
        if pending:
            check_failures(data, name, data.method(name), 0, 5, "pending async operation cannot leave invocation", err)
        else:
            require(not err, f"Unexpected {label} errors {err}")
        events = check_trace(data, work / trace, mode, entries)
        if mode != "plain":
            if canonical is None:
                canonical = events
            require(events == canonical, f"Execution order differs between consumers {label}")
    return len(canonical)


def verify(work, hosts, cached):
    data = prepare(work, cached)
    print(f"SDK {SDK} reference {FX} assembly {digest(work / DLL)}", flush=True)
    normal = compare(data, hosts, "accepted", POSITIVE)
    pending = 0
    for name in PENDING:
        pending += compare(data, hosts, name, (name, "Recovery"), pending=True)
    rejected = check_rejections(data, hosts)
    abandoned = len(PENDING) * len(INPUTS)
    print(f"async_callbacks hosts={','.join(hosts)} machines={len(data.moves)} "
          f"per_host matched={len(POSITIVE) * len(INPUTS)} invalid={rejected} pending={abandoned} "
          f"recovered={rejected + abandoned} normal_trace={normal} pending_trace={pending}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True, help="priority_plain")
    parser.add_argument("--native", type=Path, required=True, help="compat_priority")
    parser.add_argument("--audit", type=Path, help="Optionally compare bcl_audit_host priority traces")
    parser.add_argument("--cached", type=Path, help="Existing trusted --output with identical C# input hashes")
    parser.add_argument("--output", type=Path, help="Retain evidence in a new directory")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(strict=True), "trace": args.native.resolve(strict=True)}
    if args.audit:
        hosts["audit"] = args.audit.resolve(strict=True)
    cached = args.cached.resolve(strict=True) if args.cached else None
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
        verify(work, hosts, cached)
    else:
        with tempfile.TemporaryDirectory(prefix="async-callbacks-") as work:
            verify(Path(work), hosts, cached)


if __name__ == "__main__":
    main()
