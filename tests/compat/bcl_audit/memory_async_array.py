"""TASK-044. Stream byte[] async IL and exact MemoryStream overrides on .NET 10.0.14 x64.

python -B memory_async_array.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE to replace MemoryStreamAsyncArray.cs.in or --caller DLL for an existing fixture.
Compile the case as an optimized net10.0 C# 14 executable. The reference only supplies
the independent oracle and metadata. Both hosts must agree on every invocation.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from memory_slots import VIRTUAL_CALLS
from migration import require
from stream_fixture import caller_arguments, compile_caller

READ, WRITE = "06009440", "0600944B"
READ_ENTRY, WRITE_ENTRY = "06009120", "0600912E"
READ_SLOT, WRITE_SLOT = "06009121", "0600912F"
NULL_READ, NULL_WRITE = "06009162", "06009167"
NULL_STREAM = "System.IO.Stream+NullStream::"
ROOTS = {NULL_READ: NULL_STREAM + "ReadAsync", NULL_WRITE: NULL_STREAM + "WriteAsync",
         READ_ENTRY: "System.IO.Stream::ReadAsync", WRITE_ENTRY: "System.IO.Stream::WriteAsync",
         READ: "System.IO.MemoryStream::ReadAsync", WRITE: "System.IO.MemoryStream::WriteAsync"}
SELECT = {READ_SLOT: READ, WRITE_SLOT: WRITE, READ_ENTRY: READ_ENTRY, WRITE_ENTRY: WRITE_ENTRY}
VIRTUAL = VIRTUAL_CALLS | {
    (CORE, caller, pc, operand, CORE, target, "System.IO.MemoryStream::" + name)
    for caller, pc, operand, target, name in (
        (READ_ENTRY, "IL_0009", READ_SLOT, READ, "ReadAsync"),
        (WRITE_ENTRY, "IL_0009", WRITE_SLOT, WRITE, "WriteAsync"),
        (READ, "IL_001E", "06009135", "0600943E", "Read"),
        (WRITE, "IL_001E", "0600913C", "06009449", "Write"))}
VIRTUAL |= {
    (CORE, READ_ENTRY, "IL_0009", READ_SLOT, CORE, NULL_READ, ROOTS[NULL_READ]),
    (CORE, WRITE_ENTRY, "IL_0009", WRITE_SLOT, CORE, NULL_WRITE, ROOTS[NULL_WRITE]),
}
# Mixed alternates between MemoryStream, Stream.Null, a synchronized
# wrapper, and MemoryStream at the same two virtual call sites.
PATHS = {
    "Write": ("ok",), "Read": ("ok",), "Zero": ("ok", "ok"),
    "Cancel": ("cancel", "cancel"), "CancelInvalidWrite": ("bad",),
    "CancelNullRead": ("bad",), "RejectRange": ("range",), "Closed": ("fault", "fault"),
    "Fixed": ("fault",), "ReadOnly": ("fault",), "Reuse": ("ok", "reuse", "replace"),
    "Source": ("ok", "cancel"), "ClosedCancel": ("cancel", "cancel"),
    "Overlap": ("ok", "ok"), "AcrossStreams": ("ok", "ok", "replace", "replace", "reuse"),
    "Null": ("null", "null"), "FixedReadFault": ("fault",), "Large": ("ok", "ok"),
    "Mixed": ("ok", "ok"), "CacheAfterCancel": ("ok", "cancel", "reuse"),
}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *rows = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    sites, signatures = defaultdict(list), {}
    for row in rows:
        name, owner, pc, operand, slot, signature = row.split("\t")
        require(slot in SELECT and signatures.setdefault(slot, bytes.fromhex(signature)) == bytes.fromhex(signature),
                "inconsistent async MemberRef")
        sites[name].append((owner, pc, operand, SELECT[slot]))
    oracle = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    require(list(sites) == [r[1] for r in oracle] == list(PATHS) and set(signatures) == set(SELECT) and
            all(len(sites[n]) == len(paths) for n, paths in PATHS.items()) and
            all(r[0] == "Entry" and len(r) == len(INPUTS) + 2 for r in oracle), "incomplete reference")
    expected = {n: tuple(map(int, values)) for _, n, *values in oracle}
    require(all(min(values) >= 0 for values in expected.values()) and expected["Reuse"] == (1032,) * 5 and
            expected["AcrossStreams"] == (64,) * 5 and expected["CacheAfterCancel"] == (36,) * 5 and
            expected["RejectRange"] == (0, 1, 1, 1, 1), "reference task identity or validation failure")
    return expected, sites, signatures


def children(frame, *expected):
    actual = tuple((item.row[6], item.outcome if isinstance(item, LinkedFrame) else item.event)
                   for item in frame.children)
    require(actual == expected, f"wrong task path at {frame.row[7]}: {actual}")
    return frame.children


def check_frame(frame, path, counts):
    require(frame.outcome == ("unwind" if path == "bad" else "return"), "wrong async return")
    if frame.row[6] in (WRITE_ENTRY, READ_ENTRY):
        if path == "empty":
            target = NULL_READ if frame.row[6] == READ_ENTRY else NULL_WRITE
        else:
            target = READ if frame.row[6] == READ_ENTRY else WRITE
        _, frame = children(frame, ("06003F6B", "return"), (target, frame.outcome))
        require(frame.row[7] == ROOTS[target], "virtual override name changed")
        counts["wrapper"] += 1
    read = frame.row[6] == READ
    counts[path] += 1
    if path == "empty":
        require(frame.row[6] in (NULL_READ, NULL_WRITE), "missing NullStream override")
        completed = ("060045AA", "service") if frame.row[6] == NULL_READ else ("06004534", "return")
        children(frame, ("06003F6C", "return"), completed)
        return
    if path == "bad":
        children(frame, ("06009141", "unwind"))
        return
    prefix = (("06009141", "return"), ("06003F6C", "return"))
    if path == "cancel":
        *_, canceled = children(frame, *prefix, ("060045AE" if read else "060045AD", "return"))
        children(frame.children[1], ("06003F90", "return"))
        probe, _ = children(canceled, ("06003F6C", "return"), ("0600445C" if read else "060044F8", "service"))
        children(probe, ("06003F90", "return"))
        return
    sync = "0600943E" if read else "06009449"
    if path == "fault":
        *_, failure = children(frame, *prefix, (sync, "unwind"), ("060045AC" if read else "060045AB", "return"))
        children(failure, ("06004459" if read else "060044F9", "service"), ("06004574", "service"))
        return
    *_, body, completion = children(frame, *prefix, (sync, "return"), ("06004421" if read else "06004534", "return"))
    require(body.children[0].row[6] == "06009141", "missing synchronous buffer validation")
    services = []
    if path in ("reuse", "replace"):
        services.append(("0600446D", "service"))
    if read and path != "reuse":
        services.append(("060045AA", "service"))
    children(completion, *services)


def check_run(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "async result or exception mismatch")
    observed = defaultdict(list)
    for target, pc, operation, token, entry, caller in dispatch:
        code = int(operation, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, caller, pc].append("builtin")
        elif code in (0x20000, 0x20001) and token in ROOTS:
            require(target == ROOTS[token], "incorrect stream override")
            observed[entry, caller, pc].append(token)
    actual = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[6] in ROOTS)
    counts = Counter()
    for name, calls in sites.items():
        entry = "Entry::" + name
        for owner, pc, _, token in calls:
            route = [token] if name != "Null" else []
            if name == "Mixed":
                route += [{READ: NULL_READ, WRITE_ENTRY: WRITE_ENTRY}[token], "builtin", token]
            require(observed[entry, owner, pc] == route * len(INPUTS), "wrong receiver at " + name)
        for x in INPUTS:
            for repeat in range(3 if name == "Mixed" else 1):
                for (owner, pc, operand, token), path in zip(calls, PATHS[name], strict=True):
                    if path == "null":
                        continue
                    if repeat == 1:
                        path = "empty"
                        token = {READ: NULL_READ, WRITE_ENTRY: WRITE_ENTRY}[token]
                    frame = next(actual, None)
                    require(frame and frame.row == (entry, caller_hash, owner, pc, operand, CORE, token, ROOTS[token]),
                            "wrong async root at " + name)
                    if path == "range":
                        path = "ok" if x == 0 else "bad"
                    if repeat == 2 and token == READ:
                        path = "reuse"
                    check_frame(frame, path, counts)
    require(next(actual, None) is None, "extra async frame")
    return counts


def verify(hosts, runtime, out, caller, source=None):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "MemoryStreamAsyncArray", source)
    expected, sites, signatures = reference(out, caller)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")

    def run(label, fx, methods=PATHS, client=caller):
        return capture(hosts, fx, out, client, label, methods, expected, virtual_calls=VIRTUAL)

    def refused(label, fx, case, client=caller):
        values, calls, frames = run(label, fx, (case,), client)
        require(not calls and not frames and all(code == 5 for _, code in values.values()),
                label + " did not fail before execution")

    normal = run("normal", images)
    counts = check_run(normal, expected, sites, inputs[caller])
    require(counts == check_run(run("reverse", images[::-1]), expected, sites, inputs[caller]), "order changed")
    refused("missing", images[:1], "Read")
    refused("duplicate", images + images[1:], "Write")
    data = caller.read_bytes()
    for label, slot, case, old, new in (
        ("element", WRITE_ENTRY, "Write", "1d05", "1d04"),
        ("result", READ_ENTRY, "Read", "01081d05", "01091d05"),
        ("token", READ_SLOT, "Source", "0811", "0812"),
    ):
        sig = signatures[slot]
        require(data.count(sig) == 1 and sig.count(bytes.fromhex(old)) == 1, "ambiguous caller signature")
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / caller.name
            patched.write_bytes(data.replace(sig, sig.replace(bytes.fromhex(old), bytes.fromhex(new))))
            refused(label, images, case, patched)
    require(run("restored", images) == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(counts)} per order, rejected signatures and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "MemoryStreamAsyncArray")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None, args.source.resolve())
