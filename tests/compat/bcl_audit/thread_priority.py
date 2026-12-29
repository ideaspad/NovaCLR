"""Verify Priority's Thread projection and its missing-facade rejection on .NET 10.0.14 win-x64.

python -B tests/compat/bcl_audit/thread_priority.py --input PRIOR --hosts HOSTS --runtime FX --out NEW
PRIOR contains Priority.dll and the accompanying .NET reference cases.tsv from
tests/compat/priority/verify.py. HOSTS contains priority_plain.exe and bcl_audit_host.exe.
The trace proves the getter, identity and state paths only. This does not establish
the execution origin of legacy control operations or Join. Failures exit nonzero.
"""

import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import subprocess

from thread_id import (ALIVE, CORE, CREATE, GETTER, HANDLE_TYPE, INIT, INPUTS, QCALL,
                       READER, THREAD, THREAD_TYPE, Image, check_definitions, digest,
                       framework, require, state_events)

BOUNDARY = "ThreadBoundaries32Cases::"
COMPOSITION = "ThreadComposition32Cases::"
IDENTITY = COMPOSITION + "ThreadIdentity"
START = BOUNDARY + "RunningThreadStart"
NAMES = (BOUNDARY + "AbortControl", START, BOUNDARY + "SuspendControl", IDENTITY,
         COMPOSITION + "ThreadTimeout")
READERS = {"get_CurrentThread": GETTER, "get_IsAlive": ALIVE, "get_ManagedThreadId": READER}
EXTRA = {
    "Microsoft.VisualBasic.Core.dll": "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d",
    "System.Memory.dll": "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
    "System.Text.Encodings.Web.dll": "319eb068c30ae985653a31911086141f5ba26b99e0ce7ff083f455ad42d4c584",
    "System.Text.Json.dll": "ff440fd7d4ae3d5a6d080c1ebaaae7d5f4145ea162ab12bf8931e92b4311f469",
    "System.Threading.Thread.dll": THREAD,
    "System.Linq.Expressions.dll": "eb9139d158b544c11b65cd32c6bfbbc2a11bfe5e9ec61ecc94999843afd5cd2c",
}


def select(prior, cases):
    selected = {}
    for line in (prior / "cases.tsv").read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        name = "::".join(row[:2])
        if name in NAMES:
            require(name not in selected and len(row) == 2 + len(INPUTS), "invalid reference row " + name)
            selected[name] = tuple(map(int, row[2:]))
    require(set(selected) == set(NAMES), "missing Thread reference rows")
    with cases.open("x", encoding="utf-8", newline="") as out:
        for name in NAMES:
            print(*name.split("::"), *selected[name], sep="\t", file=out)
    return selected


def check_trace(caller, raw, events):
    expected = []
    counts = Counter()
    with closing(Image(caller, digest(caller))) as image:
        for i, (method, site, op, operand, entry, token) in enumerate(raw):
            if method != entry or op not in ("28", "6F") or not operand.startswith("0A"):
                continue
            require(image.method(token).full_name == method and entry in NAMES, "caller identity")
            _, (name, _, closed) = image.site(token, site, operand)
            if name not in READERS:
                continue
            callee = READERS[name]
            require(not closed and op == ("28" if callee == GETTER else "6F"), "unexpected reader")
            require(raw[i + 1] == [THREAD_TYPE + name, site, "20000", callee, entry, token], "managed dispatch")
            edge = [entry, image.sha, token, site, operand, CORE, callee, THREAD_TYPE + name]
            expected.append([*edge, "enter"])
            if not counts:
                require(callee == GETTER, "first call must initialize the thread")
                cold = [entry, CORE, GETTER, "IL_0009", INIT, CORE, INIT, THREAD_TYPE + "InitializeCurrentThread"]
                expected.extend([
                    [*cold, "enter"],
                    [entry, CORE, INIT, "IL_0004", "2B000A75", CORE, CREATE, HANDLE_TYPE + "Create", "service"],
                    [entry, CORE, INIT, "IL_0009", QCALL, CORE, QCALL, THREAD_TYPE + "GetCurrentThread", "service"],
                    [*cold, "return"],
                ])
            if callee == ALIVE:
                expected.extend(state_events(entry))
            expected.append([*edge, "return"])
            counts[entry, callee] += 1
    wanted = {(entry, GETTER): 5 for entry in NAMES}
    wanted.update({(IDENTITY, GETTER): 10, (IDENTITY, READER): 10, (START, ALIVE): 5, (IDENTITY, ALIVE): 5})
    require(counts == wanted, "unexpected reader counts")
    # Keep all nested calls within these roots, including VM boundary transitions.
    actual = []
    active = False
    for event in events:
        if event[1] == image.sha and event[6] in READERS.values():
            active = True
        if active:
            actual.append(event)
            if event[1] == image.sha and event[-1] == "return":
                active = False
    require(actual == expected, "Thread body or service trace changed")


def exercise(hosts, out, label, images, caller, cases, expected, reject=False):
    target = out / label
    target.mkdir()
    dispatch = target / "dispatch.tsv"
    managed = target / "managed.tsv"
    summary = "NovaCLR priority methods=5 rows=25 exceptions=0"
    for role, exe in (("plain", "priority_plain.exe"), ("audit", "bcl_audit_host.exe")):
        cmd = [hosts / exe, *[item for path in images for item in ("--load", path)], caller, cases]
        if role == "audit":
            cmd.extend([dispatch, managed])
        result = subprocess.run(cmd, cwd=target, capture_output=True, timeout=360)
        (target / (role + ".log")).write_bytes(result.stdout)
        (target / (role + ".err")).write_bytes(result.stderr)
        require(result.returncode == int(reject), label + " " + role + " status")
        passed = [] if reject else [f"PASS {name} 5" for name in NAMES]
        require(result.stdout.decode("ascii").splitlines() == [*passed, summary], label + " stdout")
        errors = iter(result.stderr.decode("ascii").splitlines())
        if reject:
            for name in NAMES:
                for x, value in zip(INPUTS, expected[name], strict=True):
                    sentinel = 2147483647 if value == -2147483648 else -2147483648
                    require(next(errors) == f"{name} input={x} expected={value} actual={sentinel} status=5",
                            label + " rejection output")
                    detail = next(errors)
                    require(" IL_0000: " in detail and detail.endswith(f"[Priority.dll!{name.replace('::', '.')}]"),
                            label + " rejection site")
        require(next(errors, None) is None, label + " extra diagnostic")
    streams = dispatch.read_bytes(), managed.read_bytes()
    if reject:
        require(streams == (b"", b""), label + " dispatch before rejection")
    else:
        check_trace(caller, *[[row.split("\t") for row in data.decode().splitlines()] for data in streams])
    print(label, "25 refusals" if reject else "25 matches, 30 getter, 10 id, 10 alive", flush=True)
    return streams


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("input", "hosts", "runtime", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    out, hosts, fx = args.out.resolve(), args.hosts.resolve(), args.runtime.resolve()
    out.mkdir(parents=True)
    caller = args.input.resolve() / "Priority.dll"
    cases = out / "cases.tsv"
    expected = select(args.input, cases)
    runtime, core = framework(fx)
    check_definitions(core)
    for name, sha in EXTRA.items():
        require(digest(fx / name) == sha, name + " image mismatch")
    original = [fx / "Microsoft.VisualBasic.Core.dll", runtime, core, fx / "System.Memory.dll",
                fx / "System.Text.Encodings.Web.dll", fx / "System.Text.Json.dll"]
    complete = [*original, fx / "System.Threading.Thread.dll"]
    joint = [*complete, fx / "System.Linq.Expressions.dll"]
    paths = [caller, cases, *joint, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    exercise(hosts, out, "missing-thread", original, caller, cases, expected, reject=True)
    baseline = exercise(hosts, out, "linked", complete, caller, cases, expected)
    current = exercise(hosts, out, "joint", joint, caller, cases, expected)
    require(current == baseline, "extra dependency changed dispatch or managed calls")
    require(all(digest(p) == h for p, h in hashes.items()), "changed input or host")


if __name__ == "__main__":
    main()
