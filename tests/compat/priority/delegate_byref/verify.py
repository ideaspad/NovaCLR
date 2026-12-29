"""Compare local open struct delegates to a forwarding call on .NET 10 and NovaCLR."""
import argparse
from collections import Counter, defaultdict
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
CALLS = {
    "Single": ["Step", "Step", "Step"],
    "Multicast": ["Step", "Middle", "Step", "Step", "Middle"],
    "Reuse": ["Step", "Middle", "Step"],
    "StopAndRecover": ["Step", "Fail", "Step"],
    "ByValue": ["Step"],
    "ByRefRelay": ["Advance", "Advance", "Advance"],
    "ArrayElement": ["Step"],
    "Healthy": ["Step"],
}
WRONG = {
    "WrongOwner": "Single", "WrongArgument": "Single", "WrongResult": "Single",
    "Copy": "ByValue", "InReceiver": "Single", "OutReceiver": "Single",
    "ReadOnlyElement": "ArrayElement",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(work, log, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, capture_output=True, env=env,
                            timeout=300, encoding="utf-8", errors="replace")
    text = result.stdout + result.stderr
    (work / log).write_text(text, encoding="utf-8")
    require(result.returncode == code, f"{args} exited {result.returncode}\n{text}")
    return result.stdout.splitlines(), result.stderr


def reference(work):
    run(work, "build.log", "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "--nologo", "-m:1", "-c", "Release", "-p:NuGetAudit=false")
    lines, errors = run(work, "oracle.log", "dotnet", "--fx-version", "10.0.14",
                        work / "bin/Oracle/release/Oracle.dll")
    require(lines == ["10.0.14"] and not errors, f"Unexpected reference runtime {lines} {errors}")
    require((work / "Forward.tsv").read_bytes() == (work / "Instance.tsv").read_bytes(),
            "Instance dispatch changed the reference results")
    rows = [line.split("\t") for line in (work / "Instance.tsv").read_text(encoding="ascii").splitlines()]
    require([row[:2] for row in rows] == [["RefSlots", key] for key in CALLS] and
            all(len(row) == len(INPUTS) + 2 for row in rows), f"Incomplete reference {rows}")
    return {row[1]: row for row in rows}


def check_trace(work, name, mode, trace, invalid):
    sites = {(entry, ctor) for entry, _, _, ctor in
             (row.split("\t") for row in (work / "sites.tsv").read_text(encoding="ascii").splitlines())}
    require(len(sites) == 7, "Missing open constructor sites")
    callbacks = {f"RefSlots+Counter::{key}": key for key in ("Step", "Fail", "Advance")}
    callbacks["RefSlots::Middle"] = "Middle"
    events, calls, seen, forwarded = [], defaultdict(list), Counter(), Counter()
    for row in trace.read_text(encoding="ascii").splitlines():
        caller, offset, opcode, token, entry, _ = row.split("\t")
        key = entry.removeprefix("RefSlots::")
        require(key in (["Healthy"] if invalid else CALLS), f"Unexpected entry {row}")
        if int(opcode, 16) > 0xffff:
            require(mode == "audit" and token == "00000000" and events and
                    events[-1].split("\t")[:2] == [caller, offset], f"Unexpected audit marker {row}")
            continue
        events.append(row)
        if caller == entry and opcode == "73" and (key, offset) in sites:
            seen[key, offset] += 1
        if caller in callbacks and opcode == "80":
            calls[key].append(callbacks[caller])
        if caller.startswith("RefSlots::Forward") and opcode == "28":
            forwarded[caller.removeprefix("RefSlots::")] += 1
    wanted = ["Healthy"] if invalid else CALLS
    require(dict(calls) == {key: CALLS[key] * len(INPUTS) for key in wanted},
            f"{name} {mode} callback order {dict(calls)}")
    require(seen == ({} if invalid else {site: len(INPUTS) for site in sites}),
            f"{name} {mode} construction counts {seen}")
    expected = {} if invalid else {"ForwardCopy": 5}
    if name == "Forward":
        expected.update(Forward=55, ForwardFailure=5, ForwardTick=15)
    require(forwarded == expected, f"{name} {mode} unexpected forwarding {forwarded}")
    return events


def exercise(work, hosts, cases, name, invalid=None):
    reference_file = work / f"{name}.tsv"
    entries = ["Healthy"] if invalid else list(CALLS)
    if invalid:
        reference_file.write_text("".join("\t".join(cases[key]) + "\n" for key in (invalid, "Healthy")),
                                  encoding="ascii")
    expected = [f"PASS RefSlots::{key} 5" for key in entries]
    count = len(entries) + int(bool(invalid))
    expected.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    traces = {}
    for mode, exe in hosts.items():
        trace = work / f"{name}-{mode}-raw.tsv"
        args = [] if mode == "plain" else [trace.name]
        lines, errors = run(work, f"{name}-{mode}.log", exe, name + ".dll", reference_file.name,
                            *args, code=int(bool(invalid)))
        require(lines == expected, f"{name} {mode} incomplete results {lines}")
        if invalid:
            readonly = name == "ReadOnlyElement"
            if readonly:
                offset = (work / "readonly.txt").read_text(encoding="ascii")
            else:
                offset, = [row.split("\t")[3] for row in (work / "sites.tsv").read_text().splitlines()
                           if row.startswith(invalid + "\t")]
            reason = "unproven readonly byref parameter" if readonly else "invalid open instance delegate"
            detail = f" {offset}: {reason} [RefSlots.dll!RefSlots.{invalid}]"
            failures = errors.splitlines()
            require(len(failures) == len(INPUTS) * 2, f"{name} unexpected diagnostics {errors}")
            for i, value in enumerate(INPUTS):
                message = (f"RefSlots::{invalid} input={value} expected={cases[invalid][2+i]} "
                           f"actual=-2147483648 status={5 if readonly else 3}")
                require(failures[2*i] == message and failures[2*i+1].endswith(detail),
                        f"{name} {mode} unexpected refusal {errors}")
        else:
            require(not errors, f"{name} {mode} errors {errors}")
        if mode != "plain":
            traces[mode] = check_trace(work, name, mode, trace, invalid)
    if "audit" in traces:
        require(traces["audit"] == traces["trace"], f"{name} changed between instrumented hosts")


def verify(work, hosts):
    cases = reference(work)
    for name in ("Forward", "Instance"):
        exercise(work, hosts, cases, name)
    for name, key in WRONG.items():
        exercise(work, hosts, cases, name, key)
    print(f"{len(hosts)} hosts each matched {len(CALLS) * len(INPUTS) * 2} results, "
          f"{len(WRONG) * len(INPUTS)} refusals and {len(WRONG) * len(INPUTS)} recoveries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path, help="New directory to retain DLLs, logs and traces")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(strict=True), "trace": args.native.resolve(strict=True)}
    if args.audit:
        hosts["audit"] = args.audit.resolve(strict=True)
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="nclr-ref-delegate-"))
    try:
        verify(work, hosts)
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)
