"""TASK-038/044. ValueTask stream overloads on exact MemoryStream instances.

Use .NET 10.0.14 x64 with --hosts HOSTS --runtime FX --out NEW.
--source selects a C# 14 source, --caller an existing optimized net10.0 executable.
--baseline-hosts checks the earlier adapter-only behavior at the same call sites.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from memory_async_array import children
from memory_slots import VIRTUAL_CALLS
from migration import require
from stream_fixture import caller_arguments, compile_caller

NAME = "MemoryStreamAsyncMemory"
READ, WRITE = "06009441", "0600944C"
READ_SLOT, WRITE_SLOT = "06009122", "06009130"
TARGET = {READ_SLOT: READ, WRITE_SLOT: WRITE}
ROOTS = {READ: "System.IO.MemoryStream::ReadAsync", WRITE: "System.IO.MemoryStream::WriteAsync"}
VIRTUAL = VIRTUAL_CALLS | {
    (CORE, READ, "IL_0045", "06009135", CORE, "0600943E", "System.IO.MemoryStream::Read"),
    (CORE, WRITE, "IL_0031", "0600913C", CORE, "06009449", "System.IO.MemoryStream::Write"),
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
}
SITES = {
    "Read": ((READ, "ok"),), "Write": ((WRITE, "ok"),),
    "Empty": ((WRITE, "init"), (READ, "empty")),
    "ZeroSlice": ((WRITE, "ok"), (READ, "ok")),
    "Cancel": ((WRITE, "cancel"), (READ, "cancel")),
    "Closed": ((WRITE, "fault"), (READ, "fault")),
    "ClosedCancel": ((WRITE, "cancel"), (READ, "cancel")),
    "Fixed": ((WRITE, "fault"),),
    "Overlap": ((READ, "ok"), (WRITE, "ok")),
    "Large": ((WRITE, "ok"), (READ, "ok")),
    "Source": ((READ, "ok"), (WRITE, "cancel")),
    "ReadOnly": ((WRITE, "fault"),),
}


def reference(out, caller):
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "sites.tsv").write_bytes(result.stderr)
    head, *info = result.stderr.decode("utf-8").splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    sites, signatures = defaultdict(list), {}
    for line in info:
        name, owner, pc, operand, slot, signature = line.split("\t")
        sig = bytes.fromhex(signature)
        require(slot in TARGET and signatures.setdefault(slot, sig) == sig, "inconsistent stream signature")
        sites[name].append((owner, pc, operand, TARGET[slot]))
    require(list(sites) == list(SITES) and all([s[-1] for s in sites[n]] == [s for s, _ in spec]
            for n, spec in SITES.items()), "unexpected caller overloads")
    rows = [line.split("\t") for line in result.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(SITES) and all(r[0] == "Entry" and len(r) == len(INPUTS) + 2
            for r in rows), "incomplete oracle")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(all(min(v) >= 0 for v in expected.values()) and expected["ClosedCancel"] == (3,) * 5 and
            expected["Fixed"] == (2,) * 5 and expected["Empty"] == (514,) * 5, "unexpected reference behavior")
    return expected, sites, signatures


def check_factory(frame, read, cancel):
    task = ("060045AE" if read else "060045AD") if cancel else ("060045AC" if read else "060045AB")
    creation, ctor = children(frame, (task, "return"), ("06004794" if read else "06004774", "return"))
    children(ctor)
    if cancel:
        probe, _ = children(creation, ("06003F6C", "return"), ("0600445C" if read else "060044F8", "service"))
        children(probe, ("06003F90", "return"))
    else:
        children(creation, ("06004459" if read else "060044F9", "service"), ("06004574", "service"))


def check_path(frame, path):
    require(frame.outcome == "return", "stream exception escaped instead of faulting the ValueTask")
    read = frame.row[6] == READ
    steps = [("06003F6C", "return")]
    if path == "cancel":
        probe, factory = children(frame, *steps, ("0600477A" if read else "06004779", "return"))
        children(probe, ("06003F90", "return"))
        check_factory(factory, read, True)
        return
    if read:
        steps.append(("06001938", "return"))
    steps.extend((token, "return") for token in ("06007BB8", "06000CD5", "06000CD6", "06000CD7"))
    steps.append(("0600943E" if read else "06009449", "unwind" if path == "fault" else "return"))
    if path == "fault":
        steps.append(("0600477C" if read else "0600477B", "return"))
    elif read:
        steps.append(("06004793", "return"))
    calls = children(frame, *steps)
    if read:
        children(calls[1], ("06001CC2", "return"))
    extract = calls[2 if read else 1]
    require(extract.row[4] == "2B001263", "wrong MemoryMarshal method instantiation")
    if path in ("init", "empty"):
        _, empty = children(extract, ("06001CD3", "return"), ("06000CD2", "return"))
        if path == "init":
            (initializer,) = children(empty, ("06000CF5", "return"))
            children(initializer, ("06000CD3", "return"))
        else:
            children(empty)
    else:
        children(extract, ("06001CD3", "return"), ("06000A81", "return"), ("06000A81", "return"),
                 ("06000B35", "return"), ("06008119", "return"), ("06008361", "service"), ("06000CD4", "return"))
        children(extract.children[4], ("0600811B", "service"), ("06008142", "return"))
    if path == "fault":
        check_factory(calls[-1], read, False)


def check_run(result, expected, sites, caller_hash, baseline=False):
    values, dispatch, frames = result
    require(all(values[n, x] == (v, 0) for n, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "stream result or exception mismatch")
    routes = defaultdict(list)
    for method, pc, op, token, entry, caller in dispatch:
        if 0x10000 <= int(op, 16) < 0x20000:
            routes[entry, caller, pc].append("builtin")
        elif op in ("20000", "20001") and token in ROOTS:
            require(method == ROOTS[token] and op == "20000", "incorrect stream override")
            routes[entry, caller, pc].append(token)
    roots = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[6] in ROOTS)
    counts = Counter()
    for name, calls in sites.items():
        entry = "Entry::" + name
        for owner, pc, _, token in calls:
            require(routes[entry, owner, pc] == ["builtin" if baseline else token] * len(INPUTS),
                    "wrong stream dispatch at " + name)
        for _ in INPUTS:
            for (owner, pc, operand, target), (_, path) in zip(calls, SITES[name], strict=True):
                if baseline:
                    counts["builtin"] += 1
                    continue
                frame = next(roots, None)
                require(frame and frame.row == (entry, caller_hash, owner, pc, operand, CORE, target, ROOTS[target]),
                        "wrong async root at " + name)
                check_path(frame, path)
                counts[path] += 1
    require(next(roots, None) is None, "unexpected extra stream frame")
    return counts


def verify(hosts, runtime, out, caller, baseline, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, NAME, source)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    if baseline:
        for name in ("priority_plain.exe", "bcl_audit_host.exe"):
            inputs[baseline / name] = digest(baseline / name)
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, signatures = reference(out, caller)

    def run(label, fx=images, cases=SITES, client=caller, binaries=hosts):
        return capture(binaries, fx, out, client, label, cases, expected, virtual_calls=VIRTUAL)

    def refused(label, fx, case, client=caller):
        values, calls, frames = run(label, fx, (case,), client)
        require(not calls and not frames and all(code == 5 for _, code in values.values()),
                label + " did not fail before execution")

    if baseline:
        prior = check_run(run("baseline", binaries=baseline), expected, sites, inputs[caller], True)
        print("baseline", dict(prior))
    normal = run("normal")
    counts = check_run(normal, expected, sites, inputs[caller])
    require(counts == check_run(run("reverse", images[::-1]), expected, sites, inputs[caller]), "order changed")
    refused("missing", images[:1], "Read")
    refused("duplicate", images + images[1:], "Write")
    data = caller.read_bytes()
    for label, slot, case, old, new in (
        ("element", WRITE_SLOT, "Write", "010511", "010411"),
        ("result", READ_SLOT, "Read", "010815", "010915"),
        ("token", READ_SLOT, "Read", "010511", "010512"),
        ("task", WRITE_SLOT, "Write", "200211", "200212"),
    ):
        sig = signatures[slot]
        require(data.count(sig) == 1 and sig.count(bytes.fromhex(old)) == 1, "ambiguous caller signature")
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / caller.name
            patched.write_bytes(data.replace(sig, sig.replace(bytes.fromhex(old), bytes.fromhex(new))))
            refused(label, images, case, patched)
    require(run("restored") == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(counts)} per order and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, NAME)
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None, args.source.resolve())
