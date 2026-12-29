"""TASK-044. Trace all four Stream.CopyToAsync entries on exact MemoryStream instances.

python -B tests/compat/bcl_audit/memory_copy_async.py --hosts HOSTS --runtime FX --out NEW
Use .NET 10.0.14 x64. --source replaces MemoryStreamCopyAsync.cs.in.
--caller reuses an optimized C# 14 executable. --baseline-hosts checks a preceding build
with byte-array ReadAsync and WriteAsync support but without the CopyToAsync migration.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from memory_array import SNAPSHOT_CALLS
from memory_async_array import VIRTUAL as ASYNC_CALLS
from memory_transfer import VIRTUAL_CALLS
from migration import require
from stream_fixture import caller_arguments, compile_caller

NAME = "MemoryStreamCopyAsync"
DEFAULT, SIZED, TOKEN, SLOT, COPY = "06009110", "06009111", "06009112", "06009113", "06009444"
TARGET = {DEFAULT: DEFAULT, SIZED: SIZED, TOKEN: TOKEN, SLOT: COPY}
BASE, IMPL = "System.IO.Stream::CopyToAsync", "System.IO.MemoryStream::CopyToAsync"
VIRTUAL = VIRTUAL_CALLS | ASYNC_CALLS | SNAPSHOT_CALLS | {
    (CORE, SIZED, "IL_0008", SLOT, CORE, COPY, IMPL),
    (CORE, TOKEN, "IL_0009", SLOT, CORE, COPY, IMPL),
    (CORE, COPY, "IL_0076", "0600912F", CORE, "06009167", "System.IO.Stream+NullStream::WriteAsync"),
    (CORE, COPY, "IL_0086", "0600913C", CORE, "06009449", "System.IO.MemoryStream::Write"),
}
SITES = {
    "Basic": ((DEFAULT, "write"),), "Sized": ((SIZED, "write"),), "Token": ((TOKEN, "write"),),
    "Cancel": ((SLOT, "cancel"),), "Empty": ((SLOT, "empty"),), "Invalid": ((SLOT, "range"),),
    "NullDestination": ((SLOT, "null"),), "Closed": ((TOKEN, "closed"),),
    "ReadOnly": ((SLOT, "denied"),), "Disposed": ((SIZED, "disposed"),),
    "Fixed": ((SIZED, "fault"),), "Same": ((DEFAULT, "write"),), "Overlap": ((SLOT, "write"),),
    "Repeat": ((SIZED, "write"), (SLOT, "empty")), "NullSource": ((DEFAULT, "no-call"),),
    "Mixed": ((SLOT, "write"),),
}
INVALID = {"null": "06000C99", "size": "06000CB2", "denied": "06002483", "disposed": "06002486"}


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
        sites[name].append((owner, pc, operand, slot))
    require(list(sites) == list(SITES) and all([s[-1] for s in sites[n]] == [s for s, _ in spec]
            for n, spec in SITES.items()), "unexpected caller overloads")
    rows = [line.split("\t") for line in result.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(SITES) and all(r[0] == "Entry" and len(r) == len(INPUTS) + 2
            for r in rows), "incomplete oracle")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(all(min(v) >= 0 for v in expected.values()) and expected["Fixed"] == (210,) * 5 and
            expected["Invalid"] == (1, 2, 1, 1, 2) and expected["Empty"] == (5,) * 5, "oracle invariant failed")
    return expected, sites, signatures


def check_path(frame, path, counts):
    outcome = "unwind" if path in INVALID or path == "closed" else "return"
    while frame.row[6] != COPY:
        token = frame.row[6]
        require(frame.row[7] == BASE and frame.outcome == outcome and
                len(frame.children) == 2 and all(isinstance(c, LinkedFrame) for c in frame.children),
                "unexpected CopyToAsync wrapper")
        first, frame = frame.children
        require(first.outcome == "return" and first.row[6] == ("06003F6B" if token == SIZED else "06009114") and
                frame.row[6] == (SIZED if token == DEFAULT else COPY), "wrong size/token forwarding")
        counts[token] += 1
    require(frame.row[7] == IMPL and frame.outcome == outcome, "wrong CopyToAsync outcome")
    counts[path] += 1
    children = frame.children
    require(children and children[0].row[6] == "06009143", "missing ValidateCopyToArguments")
    validator = children[0]
    if path in INVALID:
        require(len(children) == 1 and validator.outcome == "unwind" and
                validator.children[-1].row[6] == INVALID[path] and validator.children[-1].outcome == "unwind",
                "incorrect synchronous argument failure")
        return
    require(validator.outcome == "return" and children[1].row[6] == "0600942D", "incorrect source check")
    if path == "closed":
        require(len(children) == 2 and children[1].outcome == "unwind", "closed source did not throw")
        return
    require(isinstance(children[1], LinkedFrame) and children[1].outcome == "return" and
            [c.row[6] for c in children[2:6]] == ["060006EB", "06000A81", "06000B36", "06003F6C"] and
            all(c.event == "service" for c in children[2:4]) and
            all(c.outcome == "return" for c in children[4:6]), "wrong runtime type or cancellation check")
    suffix = [("06009438", "return")]
    if path == "cancel":
        suffix = [("060045AD", "return")]
    elif path == "sink":
        suffix += [("06009167", "return")]
    elif path == "fault":
        suffix += [("06009449", "unwind"), ("060045AB", "return")]
    else:
        if path == "write":
            suffix.append(("06009449", "return"))
        suffix.append(("06004534", "return"))
    require([(c.row[6], c.outcome) for c in children[6:]] == suffix, "incorrect consumption or task completion")
    if path == "sink":
        write = children[7]
        require(write.row[3:5] == ("IL_0076", "0600912F") and
                [(c.row[6], c.outcome) for c in write.children] == [("06003F6C", "return"), ("06004534", "return")] and
                validator.children[-1].row[6] == "06009152", "wrong NullStream validator or asynchronous write")
    if path in ("write", "fault"):
        write = children[7]
        require(write.row[3:5] == ("IL_0086", "0600913C") and write.children[0].row[6] == "06009141",
                "missing validated synchronous write")
    if path == "fault":
        failure = children[-1].children
        require([c.row[6] for c in failure] == ["060044F9", "06004574"] and
                all(c.event == "service" for c in failure), "incorrect fault publication")


def check_run(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[n, x] == (v, 0) for n, row in expected.items()
                for x, v in zip(INPUTS, row, strict=True)), "stream copy result or exception mismatch")
    observed = defaultdict(list)
    for target, pc, operation, token, entry, caller in dispatch:
        code = int(operation, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, caller, pc].append("builtin")
        elif code in (0x20000, 0x20001) and token in TARGET.values():
            require(target == (IMPL if token == COPY else BASE), "bad stream method name")
            observed[entry, caller, pc].append(token)
    sequence = [f.row[6] for f in frames if isinstance(f, LinkedFrame) and f.row[0] == "Entry::Repeat" and
                (f.row[6] in TARGET.values() or f.row[7].endswith(("::WriteAsync", "::ReadAsync")))]
    require(sequence == ["0600944B", SIZED, COPY, "06009120"] * len(INPUTS),
            "expected WriteAsync, CopyToAsync twice, then ReadAsync")
    roots = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[6] in TARGET.values())
    counts = Counter()
    for name, calls in sites.items():
        entry = "Entry::" + name
        for owner, pc, _, slot in calls:
            route = [] if name == "NullSource" else [TARGET[slot]]
            if name == "Mixed":
                route += [COPY, "builtin", COPY]
            require(observed[entry, owner, pc] == route * len(INPUTS), "wrong receiver dispatch for " + name)
        for x in INPUTS:
            for repeat in range(3 if name == "Mixed" else 1):
                for (owner, pc, operand, slot), (_, path) in zip(calls, SITES[name], strict=True):
                    if path == "no-call":
                        continue
                    frame = next(roots, None)
                    target = TARGET[slot]
                    require(frame and frame.row == (entry, caller_hash, owner, pc, operand, CORE, target,
                                                   IMPL if target == COPY else BASE), "wrong root for " + name)
                    if repeat == 1:
                        path = "sink"
                    if path == "range":
                        path = "size" if x <= 0 else "cancel"
                    check_path(frame, path, counts)
    require(next(roots, None) is None, "unexpected extra copy frame")
    return counts


def verify(hosts, runtime, out, caller, baseline, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, NAME, source)
    binaries = [h / n for h in (hosts, baseline) if h for n in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in (caller, *images, *binaries)}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, signatures = reference(out, caller)

    def run(label, fx=images, methods=SITES, client=caller, executables=hosts):
        return capture(executables, fx, out, client, label, methods, expected, virtual_calls=VIRTUAL)

    def refused(label, fx, case, client=caller):
        results, calls, frames = run(label, fx, (case,), client)
        require(not calls and not frames and all(status == 5 for _, status in results.values()),
                label + " did not fail before execution")

    if baseline:
        values, _, frames = run("baseline", executables=baseline)
        changed = Counter(n for n, row in expected.items() for x, v in zip(INPUTS, row, strict=True)
                          if values[n, x] != (v, 0))
        require(changed == Counter(Invalid=3, NullDestination=5, Closed=5, ReadOnly=5, Disposed=5) and
                not any(f.row[6] in TARGET.values() for f in frames), "unexpected baseline")

    normal = run("normal")
    counts = check_run(normal, expected, sites, inputs[caller])
    require(counts == check_run(run("reverse", images[::-1]), expected, sites, inputs[caller]), "order changed")
    refused("missing", images[:1], "Basic")
    refused("duplicate", images + images[1:], "Sized")
    data = caller.read_bytes()
    def after_type(sig, pos):
        # Skip the caller's compressed TypeDefOrRef, whose width depends
        # on the compiler's local metadata table, not the CoreLib RID.
        first = sig[pos]
        return pos + (1 if first < 0x80 else 2 if first < 0xc0 else 4)

    destination = after_type(signatures[DEFAULT], 3)
    token = after_type(signatures[TOKEN], after_type(signatures[TOKEN], 3) + 1)
    for label, slot, case, index, old, new in (
        ("destination", DEFAULT, "Basic", destination, 0x12, 0x11),
        ("size", SIZED, "Sized", -1, 8, 9),
        ("token", TOKEN, "Token", token, 0x11, 0x12),
        ("task", SLOT, "Empty", 2, 0x12, 0x11),
    ):
        sig = signatures[slot]
        require(data.count(sig) == 1 and sig[index] == old, "ambiguous caller signature")
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / caller.name
            replacement = bytearray(sig)
            replacement[index] = new
            patched.write_bytes(data.replace(sig, replacement))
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
