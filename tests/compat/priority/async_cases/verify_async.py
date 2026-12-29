"""Exercise callback behavior, exceptions and unsupported Task calls on both public hosts."""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CALLBACKS = ("Direct", "Conditional", "StopChain", "WrappedCancel", "Finally", "Recovery")
# Preserve the original rejection gate for older host builds. The default
# gate compares every newly supported result to the same independent oracle.
LEGACY_TERMINAL = ("Completed", "ResultProperty", "Faulted", "FromResult", "ValueResult", "Race")
B18_TERMINAL = (*LEGACY_TERMINAL, "Join", "Continue")
TERMINAL = (*B18_TERMINAL, "Suspend")
# Keep PENDING as the original matrix consumed by the pinned SDK replayer.
PENDING = {
    "Completed": "unsupported IL opcode",
    "ResultProperty": "unsupported IL opcode",
    "Faulted": "unsupported external MethodSpec",
    **dict.fromkeys(("FromResult", "ValueResult", "Join", "Race", "Continue", "Suspend"),
                    "unsupported method, sections or locals"),
}


def run(work, *args, exit_code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_PROCESSOR_COUNT"] = "1"
    process = subprocess.run(args, cwd=work, env=env, timeout=180, capture_output=True)
    if process.returncode != exit_code:
        sys.stdout.buffer.write(process.stdout)
        sys.stderr.buffer.write(process.stderr)
        raise RuntimeError(f"{args} returned {process.returncode}, expected {exit_code}")
    return process.stdout.decode().splitlines(), process.stderr.decode().splitlines()


def prepare(work, supported):
    run(work, "dotnet", "build", HERE / "AsyncCases.csproj", "--artifacts-path", work,
        "-m:1", "-c", "Release", "--nologo", "-p:NuGetAudit=false", "-p:UseSharedCompilation=false")
    dll = work / "bin/AsyncCases/release/AsyncCases.dll"
    digest = hashlib.sha256(dll.read_bytes()).hexdigest()
    rows, errors = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    order = [("AsyncCallbacks", method) for method in CALLBACKS]
    order[-1:-1] = [("AsyncThrows", "Uncaught"), *(("AsyncPending", method) for method in PENDING)]
    if errors or len(rows) != len(order):
        raise ValueError(f"incomplete managed oracle: {rows!r}, {errors!r}")
    tokens, cases, good, failures = set(), [], [], []
    for row, entry in zip(rows, order, strict=True):
        token, owner, method, *values = row.split("\t")
        if ((owner, method) != entry or not re.fullmatch("06[0-9A-F]{6}", token) or
                token in tokens or len(values) != len(INPUTS)):
            raise ValueError(f"invalid oracle row: {row}")
        tokens.add(token)
        cases.append(row.split("\t", 1)[1])
        success = owner == "AsyncCallbacks" or (owner == "AsyncPending" and method in supported)
        if success:
            good.append(cases[-1])
        for x, raw in zip(INPUTS, values, strict=True):
            expected = int(raw)
            if not -(2**31) <= expected < 2**31:
                raise ValueError(f"value out of range: {row}")
            if success:
                continue
            if owner == "AsyncThrows":
                code = 6
                reason = "System.Threading.Tasks." + (
                    "TaskCanceledException" if x < 0 else "TaskSchedulerException")
            else:
                code, reason = 5, PENDING[method]
                if supported and method == "Continue":
                    reason = "unsupported typed slot"
            sentinel = 2**31 - 1 if expected == -(2**31) else -(2**31)
            failures.append(f"{owner}::{method} input={x} expected={expected} actual={sentinel} status={code}")
            failures.append(f"  invoke: 0x{token} IL_????: {reason} [AsyncCases.dll!{owner}.{method}]")
    for name, lines in (("oracle", rows), ("callbacks", good), ("all", cases)):
        (work / f"{name}.tsv").write_text("\n".join(lines) + "\n", encoding="ascii")
    print("AsyncCases.dll SHA256", digest, flush=True)
    return dll, failures, digest, good


def check_trace(work, supported):
    entries = {f"AsyncCallbacks::{method}" for method in CALLBACKS} | {"AsyncThrows::Uncaught"}
    entries.update(f"AsyncPending::{method}" for method in supported)
    observed = Counter()
    suspended = []
    for row in (work / "raw.tsv").read_text(encoding="ascii").splitlines():
        caller, site, op, token, entry, method = row.split("\t")
        if (entry not in entries or not re.fullmatch(r"IL_[0-9A-F]{4}", site) or
                not re.fullmatch(r"06[0-9A-F]{6}", method) or not re.fullmatch(r"[0-9A-F]{8}", token)):
            raise ValueError(f"invalid trace or executed an unsupported method: {row}")
        observed[entry, caller, op] += 1
        if entry == "AsyncPending::Suspend":
            suspended.append((caller, op))
    if {item[0] for item in observed} != entries:
        raise ValueError("incomplete execution trace")
    # Check calls made by the entry itself separately from its delegate body.
    expected_ops = {
        "Completed": "28 6F",
        "ResultProperty": "28 6F",
        "Faulted": "73 28 6F",
        "FromResult": "28 6F 28",
        "ValueResult": "73 28 28",
        "Race": "28 28 28 6F 28 6F 28",
        "Join": "28 28 28 28 28 28 28 6F 28",
        "Continue": "73 28 73 6F 6F 28",
    }
    for method in supported:
        if method == "Suspend":
            check_suspension(suspended)
            continue
        entry = f"AsyncPending::{method}"
        calls = Counter({op: n for (owner, caller, op), n in observed.items()
                         if owner == entry and caller == entry})
        if calls != Counter(expected_ops[method].split() * len(INPUTS)):
            raise ValueError(f"incorrect task calls in {method}: {calls}")
    if "Continue" in supported:
        key = "AsyncPending::Continue"
        for caller, opcode, per_call in (("Resume", "6F", 1), ("Resume", "28", 2), ("Apply", "7D", 1)):
            if observed[key, f"AsyncReceiver::{caller}", opcode] != len(INPUTS) * per_call:
                raise ValueError(f"unexpected synchronous continuation trace: {caller} {opcode}")
    # Each invocation of Apply has exactly one field store. A thrown
    # cancellation must stop the multicast delegate before its last handler.
    for method, count in zip(CALLBACKS, (10, 3, 5, 0, 10, 5), strict=True):
        if observed[f"AsyncCallbacks::{method}", "AsyncReceiver::Apply", "7D"] != count:
            raise ValueError(f"unexpected Apply invocation count in {method}")
    if observed["AsyncCallbacks::StopChain", "AsyncReceiver::Cancel", "73"] != 5:
        raise ValueError("missing cancellation throws")


def check_suspension(observed):
    # Require two distinct runs of the same generated MoveNext for every
    # input, separated by returning to the caller and completing the source.
    entry = "AsyncPending::Suspend"
    builder = "AsyncPending::Wait"
    machines = {caller for caller, _ in observed if caller.endswith("::MoveNext")}
    if len(machines) != 1:
        raise ValueError(f"unexpected state machine bodies: {machines!r}")
    machine, = machines
    expected = []
    for x in INPUTS:
        for caller, sequence in (
            (entry, "73 6F 28"),
            (builder, "28 7D 7D 7D 7C 28"),
            (machine, "7B 7B 6F 28 28 7D 7D 7C 28"),
            (builder, "7C 28"),
            (entry, "6F 73 6F" if x == 0 else "6F 6F"),
            (machine, "7B 7B 7C 7D 28 7D 7C 28"),
            (entry, "6F 28"),
        ):
            expected.extend((caller, op) for op in sequence.split())
    if observed != expected:
        raise ValueError("missing or out-of-order suspension, source completion or resumption")


def check_blocked(work, native, plain):
    """Require refusal at the actual blocking operation, after executing the task source."""
    directory = work / "blocked"
    directory.mkdir()
    shutil.copyfile(HERE / "Blocked.cs.in", directory / "Blocked.cs")
    shutil.copyfile(HERE.parent / "Priority.csproj", directory / "Priority.csproj")
    run(directory, "dotnet", "build", "Priority.csproj", "--artifacts-path", "build",
        "-m:1", "-c", "Release", "--nologo", "-p:NuGetAudit=false", "-p:UseSharedCompilation=false")
    fixture = directory / "build/bin/Priority/release/Priority.dll"
    entries = ("Result", "Await", "Configured", "Wait")
    rows = [f"BlockedCases\t{name}" + "\t0" * len(INPUTS) for name in entries]
    (directory / "blocked.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    diagnostics = []
    for host in (native, plain):
        options = ["trace.tsv"] if host == native else []
        lines, errors = run(directory, host, fixture, "blocked.tsv", *options, exit_code=1)
        if lines != ["NovaCLR priority methods=4 rows=20 exceptions=0"] or len(errors) != 40:
            raise ValueError(f"blocking task was accepted: {lines!r}, {errors!r}")
        for i, name in enumerate(entries, 1):
            for j, x in enumerate(INPUTS):
                start = 2 * ((i - 1) * len(INPUTS) + j)
                actual, diagnostic = errors[start:start + 2]
                expected = f"BlockedCases::{name} input={x} expected=0 actual=-2147483648 status=5"
                message = (f"  invoke: 0x{0x06000000 + i:08X} IL_????: pending task cannot block "
                           f"the current invocation [Priority.dll!BlockedCases.{name}]")
                if actual != expected or re.sub(r" IL_[0-9A-F]{4}:", " IL_????:", diagnostic) != message:
                    raise ValueError(f"wrong blocking diagnostic: {actual!r} {diagnostic!r}")
        diagnostics.append(errors)
    if diagnostics[0] != diagnostics[1]:
        raise ValueError("blocking diagnostics differ between hosts")
    trace = (directory / "trace.tsv").read_text(encoding="ascii").splitlines()
    created = Counter(row.split("\t")[4] for row in trace if row.split("\t")[2] == "73")
    if created != Counter({f"BlockedCases::{name}": len(INPUTS) for name in entries}):
        raise ValueError(f"missing task source construction: {created}")
    print("Both hosts refused 20 blocking reads of pending tasks")


def verify(work, native, plain, baseline=False, b17=False, b18=False):
    if native.samefile(plain):
        raise ValueError("supply both the instrumented and ordinary host")
    supported = () if baseline else LEGACY_TERMINAL if b17 else B18_TERMINAL if b18 else TERMINAL
    dll, failures, digest, good = prepare(work, supported)
    passes = [f"PASS {owner}::{method} 5" for owner, method, *_ in (row.split("\t") for row in good)]
    summary = f"NovaCLR priority methods={len(good)} rows={len(good) * len(INPUTS)} exceptions=0"
    diagnostics = []
    for exe in (native, plain):
        lines, errors = run(work, exe, dll, "callbacks.tsv")
        if errors or lines != passes + [summary]:
            raise ValueError(f"callback mismatch: {lines!r}, {errors!r}")
        extra = ["raw.tsv"] if exe == native else []
        lines, errors = run(work, exe, dll, "all.tsv", *extra, exit_code=1)
        if lines != passes + ["NovaCLR priority methods=16 rows=80 exceptions=5"]:
            raise ValueError(f"incomplete mixed replay: {lines!r}")
        for line, expected in zip(errors, failures, strict=True):
            if re.sub(r" IL_[0-9A-F]{4}:", " IL_????:", line) != expected:
                raise ValueError(f"diagnostic mismatch: {line!r}, expected {expected!r}")
        diagnostics.append(errors)
    if diagnostics[0] != diagnostics[1]:
        raise ValueError("the two hosts disagree on IL sites")
    check_trace(work, supported)
    if hashlib.sha256(dll.read_bytes()).hexdigest() != digest:
        raise ValueError("fixture changed during replay")
    if "Suspend" in supported:
        check_blocked(work, native, plain)
    count = len(supported) * len(INPUTS)
    print(f"Both hosts passed: 30 callback results, {count} task results, "
          f"5 exceptions, {45 - count} unsupported Task calls per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    legacy = parser.add_mutually_exclusive_group()
    legacy.add_argument("--baseline", action="store_true", help="Replay the original b10 rejection gate")
    legacy.add_argument("--b17", action="store_true", help="Replay the six terminal task cases supported in b17")
    legacy.add_argument("--b18", action="store_true", help="Replay the b18 gate that rejects Suspend")
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="nclr-async-cases-")).resolve()
    try:
        verify(work, args.native.resolve(strict=True), args.plain.resolve(strict=True),
               args.baseline, args.b17, args.b18)
    except BaseException:
        print(f"Retained inputs: {work}", file=sys.stderr)
        raise
    if not args.output:
        shutil.rmtree(work)
