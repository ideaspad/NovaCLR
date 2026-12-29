"""TASK-044. Verify Stream and NullStream virtual calls on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/stream_overrides.py --hosts HOSTS --runtime FX --out NEW
Use --source for StreamOverrides.cs outside this directory or --caller for a Release executable.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from memory_copy_async import VIRTUAL as COPY_CALLS
from migration import require
from stream_fixture import caller_arguments, compile_caller

NAME = "StreamOverrides"
NULL = "System.IO.Stream+NullStream::"
VIRTUAL = COPY_CALLS | {
    (CORE, caller, pc, slot, CORE, token, NULL + name)
    for caller, pc, slot, token, name in (
        ("0600910E", "IL_0008", "0600910F", "06009157", "CopyTo"),
        ("06009111", "IL_0008", "06009113", "06009158", "CopyToAsync"),
        ("06009112", "IL_0009", "06009113", "06009158", "CopyToAsync"),
        ("06009114", "IL_0007", "06009105", "06009153", "get_CanSeek"),
        ("06009114", "IL_000F", "06009107", "06009154", "get_Length"),
        ("06009114", "IL_0016", "06009108", "06009155", "get_Position"),
        ("0600911A", "IL_0006", "0600911B", "0600915B", "FlushAsync"),
    )
} | {
    (CORE, "0600911A", "IL_0006", "0600911B", CORE, "06009432", "System.IO.MemoryStream::FlushAsync"),
    (CORE, "06009432", "IL_0012", "06009119", CORE, "06009431", "System.IO.MemoryStream::Flush"),
}

# One item per caller callvirt. Each sequence starts with the actual entry
# MethodDef and includes its significant slots and task completion operations.
# The repeated Mixed site also visits the existing synchronized wrapper.
PATHS = {
    "EmptySource": ("910E 9157", "9157"),
    "EmptyAsync": ("9110 9111 9158 4534", "9111 9158 4534", "9112 9158 4534", "9158 4534"),
    "EmptyCancel": ("9112 9158 45AD", "9158 45AD"),
    "Sink": ("944E 9165", "910E 9443 9143 9152 9438 9165"),
    "SinkAsync": ("9111 9444 9143 9152 9438 9167 4534", "9444 9143 9152 9438 4534"),
    "SinkCancel": ("9112 9444 9143 9152 45AD",),
    "Invalid": ("9444 9143", "9443 9143"),
    "Closed": ("9112 9444 9143 9152",),
    "Flush": ("9431", "911A 9432 9431 4534", "9432 45AD"),
    "EmptyFlush": ("915A", "911A 915B 4534", "915B 45AD"),
    "Read": ("9120 9162 45AA", "9162 45AA", "9162 45AE"),
    "Write": ("912E 9167 4534", "9167 4534", "9167 45AD"),
    "Mixed": ("9444 9143 9438 9449 4534", "9158 4534", "9444 9143 9152 9438 9167 4534",
              "builtin", "9444 9143 9438 9449 4534"),
}
TRACKED = {"0600" + token for paths in PATHS.values() for path in paths for token in path.split()
           if token != "builtin"}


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
        name, owner, pc, member, slot, raw = row.split("\t")
        sites[name].append((owner, pc, member))
        require(signatures.setdefault(slot, bytes.fromhex(raw)) == bytes.fromhex(raw), "slot signature drift")
    values = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    require(list(sites) == [r[1] for r in values] == list(PATHS) and
            all(r[0] == "Entry" and len(r) == len(INPUTS) + 2 for r in values) and
            all(len(sites[n]) == (1 if n == "Mixed" else len(p)) for n, p in PATHS.items()), "incomplete oracle")
    expected = {n: tuple(map(int, v)) for _, n, *v in values}
    require(all(min(row) >= 0 for row in expected.values()) and
            expected["Invalid"] == tuple(x & 255 for x in INPUTS) and
            expected["Closed"] == (1,) * len(INPUTS), "unexpected reference conditions")
    return expected, sites, signatures


def check_run(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, row in expected.items()
                for x, v in zip(INPUTS, row, strict=True)), "stream result or exception mismatch")
    routes = defaultdict(list)
    for target, pc, op, token, entry, owner in dispatch:
        code = int(op, 16)
        if 0x10000 <= code < 0x20000:
            routes[entry, owner, pc].append("builtin")
        elif code in (0x20000, 0x20001):
            routes[entry, owner, pc].append(token)
    roots = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[6] in TRACKED)
    count = 0
    for name, paths in PATHS.items():
        entry = "Entry::" + name
        calls = sites[name] * (len(paths) if name == "Mixed" else 1)
        wanted = defaultdict(list)
        for (owner, pc, _), path in zip(calls, paths, strict=True):
            wanted[entry, owner, pc].append("builtin" if path == "builtin" else "0600" + path[:4])
        for key, expected_route in wanted.items():
            require(routes[key] == expected_route * len(INPUTS), f"wrong dispatch at {key}")
        for _ in INPUTS:
            for (owner, pc, member), path in zip(calls, paths, strict=True):
                if path == "builtin":
                    continue
                frame = next(roots, None)
                require(frame and frame.row[:6] == (entry, caller_hash, owner, pc, member, CORE),
                        "wrong root at " + entry)
                outcome = "unwind" if name in ("Invalid", "Closed") else "return"
                require(frame.outcome == outcome, "wrong synchronous failure at " + entry)
                actual = [e.row[6] for e in frame.events()
                          if e.event in ("enter", "service") and e.row[6] in TRACKED]
                require(actual == ["0600" + t for t in path.split()], f"wrong frame sequence at {entry}: {actual}")
                count += 1
    require(next(roots, None) is None, "unexpected stream root")
    return count


def verify(hosts, runtime, out, caller, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, NAME, source)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")
    expected, sites, signatures = reference(out, caller)

    def run(label, fx, methods=PATHS, client=caller):
        return capture(hosts, fx, out, client, label, methods, expected, virtual_calls=VIRTUAL)

    def refused(label, fx, case, client=caller):
        values, calls, frames = run(label, fx, (case,), client)
        require(not calls and not frames and all(code == 5 for _, code in values.values()),
                label + " did not fail before execution")

    normal = run("normal", images)
    count = check_run(normal, expected, sites, inputs[caller])
    require(count == check_run(run("reverse", images[::-1]), expected, sites, inputs[caller]), "order changed")
    refused("missing", images[:1], "Flush")
    refused("duplicate", images + images[1:], "EmptyCancel")
    data = caller.read_bytes()
    for label, slot, case, old, new in (
        ("flush-token", "0600911B", "EmptyFlush", "11", "12"),
        ("array-element", "06009121", "Read", "1d05", "1d04"),
    ):
        sig = signatures[slot]
        require(data.count(sig) == 1 and sig.count(bytes.fromhex(old)) == 1, "ambiguous caller signature")
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / caller.name
            patched.write_bytes(data.replace(sig, sig.replace(bytes.fromhex(old), bytes.fromhex(new))))
            refused(label, images, case, patched)
    require(run("restored", images) == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} stream roots per order, rejections and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, NAME)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None, args.source.resolve())
