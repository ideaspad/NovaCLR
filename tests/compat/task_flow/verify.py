"""Run one Release image under .NET 10.0.14 and both NovaCLR priority hosts."""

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
NAMES = (
    "ResumeInline", "ResumeQueued", "RunThrow", "Queued", "Cold", "Fault", "NoFlowQueue", "NoFlowInline",
    "NoFlowFault", "NestedQueue", "Safe", "Unsafe", "Continue", "ContinueSuppressed", "RestoreWorker",
    "Nested", "FlowOff", "FlowOffDeferred", "IsolatedInner", "Closure", "CancelCallback", "PassContext", "Wrapped",
    "RestoreIdentity", "Recovery",
)
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
BOUNDARY = ("Publish", "OldKey", "OldSnapshot", "Rewrite", "PhysicalKey", "LongKey", "DirectStatic", "ByRef", "Return")


def run(work, label, *cmd, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_PROCESSOR_COUNT="1",
               DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1")
    p = subprocess.run(cmd, cwd=work, env=env, capture_output=True, timeout=360)
    (work / f"{label}.out").write_bytes(p.stdout)
    (work / f"{label}.err").write_bytes(p.stderr)
    out = p.stdout.decode("utf-8", "replace")
    err = p.stderr.decode("utf-8", "replace")
    if p.returncode != code or (not code and err):
        raise ValueError(f"{label} exit {p.returncode}\n{out}\n{err}")
    return out.splitlines(), err.splitlines()


def check_trace(work, raw):
    ids = {}
    for row in (work / "machines.tsv").read_text(encoding="ascii").splitlines():
        name, method, token = row.split("\t")
        if method in ids or not re.fullmatch("06[0-9A-F]{6}", token):
            raise ValueError(row)
        ids[method] = name, token
    expected = {("ResumeInline", "Resume"): 2, ("ResumeQueued", "Resume"): 2,
                ("PassContext", "Replay"): 2, ("Wrapped", "DelayRead"): 2}
    for name in ("Nested", "FlowOff", "FlowOffDeferred"):
        expected[name, "Inner"] = expected[name, "Outer"] = 2
    expected["IsolatedInner", "Inner"] = expected["IsolatedInner", "Borrow"] = 2
    if sorted(x[0] for x in ids.values()) != sorted({name for _, name in expected}):
        raise ValueError(f"unexpected state machines {ids}")
    for name in ("Queued", "Cold", "Fault", "NoFlowQueue", "NoFlowInline", "NoFlowFault", "NestedQueue",
                 "Safe", "Unsafe", "Continue", "ContinueSuppressed", "RestoreWorker", "CancelCallback"):
        expected[name, "Read"] = 1
    seen = set()
    sites = defaultdict(Counter)
    for line in raw.read_text(encoding="ascii").splitlines():
        method, il, op, operand, entry, token = line.split("\t")
        if not entry.startswith("FlowCases::") or not re.fullmatch(r"IL_[0-9A-F]{4,8}", il):
            raise ValueError(line)
        name = entry.partition("::")[2]
        seen.add(name)
        if method in ids:
            source, value = ids[method]
            if value != token:
                raise ValueError(f"wrong MoveNext token {line}")
        elif method == "FlowCases+Worker::Read":
            source = "Read"
        elif method.endswith("::MoveNext"):
            raise ValueError(f"unknown MoveNext {line}")
        else:
            continue
        sites[name, source][int(il[3:], 16), op] += 1
    if seen != set(NAMES) or set(sites) != set(expected):
        raise ValueError(f"missing or extra trace sites {seen} {set(sites)}")
    for key, count in expected.items():
        first = min(sites[key])
        if first[1] != "7B" or sites[key][first] != count * len(INPUTS):
            raise ValueError(f"wrong first-field read count {key} {sites[key]}")


def check_boundary(work, hosts, dll):
    cases = work / "boundary.tsv"
    cases.write_text("".join("FlowBoundary\t" + name + "\t" + "\t".join(map(str, INPUTS)) + "\n"
                             for name in BOUNDARY), encoding="ascii")
    passed = ("Publish", "Rewrite")
    expected = [f"PASS FlowBoundary::{name} 5" for name in passed]
    expected.append(f"NovaCLR priority methods={len(BOUNDARY)} rows={len(BOUNDARY) * 5} exceptions=0")
    rejected = [(name, str(x)) for name in BOUNDARY if name not in passed for x in INPUTS]
    baseline = None
    for label, host in hosts:
        out, err = run(work, f"boundary-{label}", host, dll, cases, code=1)
        errors = []
        for line, detail in zip(err[::2], err[1::2], strict=True):
            match = re.fullmatch(r"FlowBoundary::(\w+) input=(-?\d+) expected=-?\d+ actual=-?\d+ status=5", line)
            if not match or not detail.startswith("  invoke:"):
                raise ValueError(f"invalid refusal {line} {detail}")
            if match[1] in {"OldKey", "OldSnapshot"} and "belongs to another invocation" not in detail:
                raise ValueError(f"missing lifetime check {detail}")
            errors.append(match.groups())
        if errors != rejected or out != expected or baseline is not None and err != baseline:
            raise ValueError(f"wrong boundary results {out} {err}")
        baseline = err


def verify(work, native, plain, repeat):
    if native.samefile(plain):
        raise ValueError("supply separate instrumented and ordinary hosts")
    for file in ("TaskFlow.csproj", "Program.cs", "Boundary.cs"):
        shutil.copyfile(HERE / file, work / file)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    if run(work, "sdk", "dotnet", "--version")[0][-1] != "10.0.403":
        raise ValueError("expected SDK 10.0.403")
    run(work, "build", "dotnet", "build", "TaskFlow.csproj", "--disable-build-servers", "-m:1",
        "-c", "Release", "-o", "out", "-p:NuGetAudit=false", "-p:UseSharedCompilation=false", "--nologo")
    dll = work / "out/TaskFlow.dll"
    digest = hashlib.sha256(dll.read_bytes()).hexdigest()
    print("TaskFlow.dll SHA256", digest, flush=True)
    hosts = (("plain", plain), ("native", native))
    first = None
    for iteration in range(1, repeat + 1):
        rows, _ = run(work, f"oracle-{iteration}", "dotnet", "--fx-version", "10.0.14", dll)
        for key, row in zip(NAMES, rows, strict=True):
            owner, name, *values = row.split("\t")
            if owner != "FlowCases" or name != key or len(values) != 5 or any(
                    not -(2**31) <= int(v) < 2**31 for v in values):
                raise ValueError(row)
        if first is not None and first != rows:
            raise ValueError("unstable managed reference")
        first = rows
        shift = (iteration - 1) * 7 % len(rows)
        order = rows[shift:] + rows[:shift]
        cases = work / f"cases-{iteration}.tsv"
        cases.write_text("\n".join(order) + "\n", encoding="ascii")
        expected = ["PASS FlowCases::" + row.split("\t")[1] + " 5" for row in order]
        expected.append(f"NovaCLR priority methods={len(rows)} rows={5 * len(rows)} exceptions=0")
        raw = work / f"raw-{iteration}.tsv"
        for label, host in hosts:
            extra = [raw] if host == native else []
            out, _ = run(work, f"{label}-{iteration}", host, dll, cases, *extra)
            if out != expected:
                raise ValueError(f"wrong {label} results {out}")
        check_trace(work, raw)
        print(f"round {iteration}: both hosts matched {len(rows)*5} observations and trace checks", flush=True)
    check_boundary(work, hosts, dll)
    if hashlib.sha256(dll.read_bytes()).hexdigest() != digest:
        raise ValueError("fixture changed during replay")
    print("Both hosts passed 10 holder operations and rejected 35 stale or unsupported operations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--repeat", type=int, default=3, choices=range(1, 11))
    args = parser.parse_args()
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="nova-task-flow-")).resolve()
    try:
        verify(directory, args.native.resolve(strict=True), args.plain.resolve(strict=True), args.repeat)
    except BaseException:
        print("Retained:", directory)
        raise
    if not args.output:
        shutil.rmtree(directory)
