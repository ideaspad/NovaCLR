"""Compare context, scheduler and real state-machine dispatch to independent .NET 10.0.14 runs."""

import argparse
from collections import Counter, defaultdict
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
METHODS = (
    "Queued", "Inline", "InlineFault", "ContinueInline", "NoScheduler", "SchedulerIdentity",
    "SchedulerInline", "SchedulerPost", "SchedulerContinue", "SchedulerAwait", "StartAndRestore",
    "CompleteInline", "CompleteDeferred", "Locals", "LocalsDeferred", "Suppressed", "PairAwait",
    "Safe", "Unsafe", "ConfiguredSafe", "ConfiguredUnsafe", "ObserverWrite", "ContextIdentity", "ResumeFailure",
    "SchedulerCanceled", "ValueFlow", "NestedCompletion", "Recovery",
)
# Each count is a number of visits per input, not an instruction total.
MACHINES = {
    ("SchedulerAwait", "YieldOnScheduler"): 3,
    ("StartAndRestore", "ChangeContext"): 2,
    ("CompleteInline", "ChangeContext"): 1,
    ("CompleteDeferred", "ChangeContext"): 2,
    ("Locals", "Carry"): 3,
    ("LocalsDeferred", "Carry"): 2,
    ("Suppressed", "Branch"): 2,
    ("PairAwait", "ContinuePair"): 3,
    ("ContextIdentity", "CarryIdentity"): 2,
    ("ResumeFailure", "ObserveFailure"): 2,
    ("ValueFlow", "CarryValue"): 2,
    ("NestedCompletion", "Producer"): 2,
    ("NestedCompletion", "Consumer"): 2,
}
INSPECT = {
    "Queued", "Inline", "InlineFault", "ContinueInline", "SchedulerInline",
    "SchedulerPost", "SchedulerContinue",
}
OBSERVE = {"Safe", "Unsafe", "ConfiguredSafe", "ConfiguredUnsafe"}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(work, label, *command, timeout=180):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_PROCESSOR_COUNT="1", DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1", DOTNET_NOLOGO="1")
    completed = subprocess.run(command, cwd=work, env=env, timeout=timeout, capture_output=True)
    (work / f"{label}.out").write_bytes(completed.stdout)
    (work / f"{label}.err").write_bytes(completed.stderr)
    stdout = completed.stdout.decode("utf-8", errors="replace")
    stderr = completed.stderr.decode("utf-8", errors="replace")
    if completed.returncode != 0 or stderr:
        raise RuntimeError(f"{label} exited {completed.returncode}\n{stdout}\n{stderr}")
    return stdout.splitlines()


def prepare(work):
    for filename in ("TaskContext.csproj", "Program.cs", "Boundary.cs"):
        shutil.copyfile(HERE / filename, work / filename)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    if run(work, "sdk", "dotnet", "--version")[-1] != "10.0.403":
        raise ValueError("expected SDK 10.0.403")
    run(work, "build", "dotnet", "build", "TaskContext.csproj", "-m:1", "-c", "Release",
        "--disable-build-servers", "-p:UseSharedCompilation=false", "-p:NuGetAudit=false",
        "--nologo", "-o", "out", timeout=600)
    return work / "out" / "TaskContext.dll"


def reference(work, dll, iteration):
    rows = run(work, f"oracle-{iteration}", "dotnet", "--fx-version", "10.0.14", dll)
    for name, row in zip(METHODS, rows, strict=True):
        owner, actual, *values = row.split("\t")
        if owner != "ContextCases" or actual != name or len(values) != 5 or any(
                not -(2**31) <= int(v) < 2**31 for v in values):
            raise ValueError(f"invalid reference row {row}")
    cases = work / f"cases-{iteration}.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    return rows, cases


def check_trace(work, raw):
    machines = {}
    for row in (work / "machines.tsv").read_text(encoding="ascii").splitlines():
        source, caller, token = row.split("\t")
        if caller in machines or not re.fullmatch("06[0-9A-F]{6}", token):
            raise ValueError(f"invalid state machine identity {row}")
        machines[caller] = source, token
    if sorted(item[0] for item in machines.values()) != sorted({name for _, name in MACHINES}):
        raise ValueError(f"unexpected state machines {machines}")
    counts = defaultdict(Counter)
    ids = {}
    seen = set()
    for row in raw.read_text(encoding="ascii").splitlines():
        caller, il, opcode, operand, entry, token = row.split("\t")
        if not (entry.startswith("ContextCases::") and re.fullmatch(r"IL_[0-9A-F]{4,8}", il)
                and re.fullmatch("[0-9A-F]{2,4}", opcode) and re.fullmatch("[0-9A-F]{8}", operand)
                and re.fullmatch("06[0-9A-F]{6}", token)):
            raise ValueError(f"invalid trace {row}")
        name = entry.partition("::")[2]
        seen.add(name)
        if caller in machines:
            source, expected = machines[caller]
            if expected != token:
                raise ValueError(f"wrong MoveNext identity {row}")
        elif caller in {"ContextCases+Worker::Inspect", "ContextCases+Observer::Observe",
                        "ContextCases+Observer::Write"}:
            source = caller.partition("::")[2]
            if ids.setdefault(caller, token) != token:
                raise ValueError(f"callback identity changed {row}")
        elif caller.endswith("::MoveNext"):
            raise ValueError(f"unexpected state machine {row}")
        else:
            continue
        counts[name, source][int(il[3:], 16), opcode] += 1
    if seen != set(METHODS):
        raise ValueError(f"wrong trace coverage {seen}")
    expected = dict(MACHINES)
    expected.update({(name, "Inspect"): 1 for name in INSPECT})
    expected.update({(name, "Observe"): 1 for name in OBSERVE})
    expected["ObserverWrite", "Write"] = 1
    actual = {}
    for key, sites in counts.items():
        first = min(sites)
        if first[1] != "7B":
            raise ValueError(f"missing initial state or count read {key} {first}")
        actual[key] = sites[first]
    expected = {key: visits * 5 for key, visits in expected.items()}
    if actual != expected:
        raise ValueError(f"wrong managed dispatch counts\nexpected {expected}\nactual {actual}")
    return sum(actual[key] for key in MACHINES), sum(actual.values())


def verify(work, native, plain, embedded, repeat):
    dll = prepare(work)
    initial = digest(dll)
    print("SDK 10.0.403, framework 10.0.14", flush=True)
    for path in (dll, native, plain, embedded):
        print(f"{path.name} SHA256 {digest(path)}", flush=True)
    passes = [f"PASS ContextCases::{name} 5" for name in METHODS]
    passes.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * 5} exceptions=0")
    baseline = None
    for iteration in range(1, repeat + 1):
        rows, cases = reference(work, dll, iteration)
        if baseline is not None and rows != baseline:
            raise ValueError("unstable managed observations")
        baseline = rows
        raw = work / f"raw-{iteration}.tsv"
        if run(work, f"plain-{iteration}", plain, dll, cases) != passes:
            raise ValueError("incomplete plain results")
        if run(work, f"trace-{iteration}", native, dll, cases, raw) != passes:
            raise ValueError("incomplete trace results")
        visits, total = check_trace(work, raw)
        worker = run(work, f"embedded-{iteration}", embedded, dll, *METHODS)
        for expected, actual in zip(rows, worker, strict=True):
            if expected != actual:
                raise ValueError(f"embedded result mismatch\n.NET {expected}\nNovaCLR {actual}")
        if digest(dll) != initial:
            raise ValueError("input assembly changed during replay")
        print(f"round {iteration}: {len(rows) * 5} values per plain, trace, worker and owner, "
              f"{visits} MoveNext entries and {total - visits} delegate entries, ABI rejections OK",
              flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--embedded", required=True, type=Path)
    parser.add_argument("--repeat", default=3, type=int)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    hosts = tuple(path.resolve(strict=True) for path in (args.native, args.plain, args.embedded))
    if len(set(hosts)) != 3:
        parser.error("pass three distinct executables")
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="nova-task-context-"))
    if args.output:
        work.mkdir(parents=True, exist_ok=False)
    print(f"Task context replay in {work}", flush=True)
    verify(work, *hosts, args.repeat)
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
