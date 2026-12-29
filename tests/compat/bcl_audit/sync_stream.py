"""TASK-044. Check the .NET 10.0.14 SyncStream critical sections in both Windows x64 hosts.

python -B tests/compat/bcl_audit/sync_stream.py --hosts HOSTS --runtime FX --out NEW
Use --source for SyncOps.cs outside this directory or --caller to reuse a Release caller.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from migration import require
from stream_fixture import caller_arguments, compile_caller
from sync_slots import MEMORY, SLOTS, SYNC, SYNC_CALLS, check_sync

THREADING = "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad"
# Source order for each callvirt group. Alias repeats the same two IL sites.
METHODS = {
    "Flush": ("Flush", "ReadByte", "Flush"),
    "Byte": ("WriteByte", "WriteByte", "ReadByte", "ReadByte", "ReadByte"),
    "Arrays": ("Write", "Read"),
    "Short": ("Read", "Write", "Read", "Read"),
    "Closed": ("WriteByte", "ReadByte", "Flush"),
    "Alias": ("WriteByte", "Flush"),
    "Empty": ("Flush", "WriteByte", "Write", "Read", "ReadByte"),
    "Lock": ("Flush", "ReadByte", "WriteByte"),
}
FAIL = {("Short", 0), ("Short", 1), ("Closed", 0), ("Closed", 1), ("Lock", 2)}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          check=True, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, field, *records = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    require(field.split("\t") == ["field", "04001D31", "0021", "0612A328"], "wrong inner field")
    bodies, sites = {}, defaultdict(list)
    for record in records:
        kind, name, *parts = record.split("\t")
        if kind == "body":
            token, decl, clause, start, length, handler, scope, raw = parts
            wrapper, _, slot, _, _, pc = SLOTS[name]
            require(name not in bodies and token == wrapper and decl == slot and clause == "Finally" and
                    int(start) + int(length) == int(handler) and int(scope) == 10 and
                    int(handler) + 4 == int(pc[3:], 16), "wrong slot or finally clause")
            bodies[name] = bytes.fromhex(raw)
        else:
            require(kind == "site" and len(parts) == 4, "unknown reference metadata")
            sites[name].append(tuple(parts))
    require(set(bodies) == set(SLOTS) and list(sites) == list(METHODS) and
            all(tuple(site[-1] for site in sites[n]) == methods for n, methods in METHODS.items()),
            "missing stream sites")
    rows = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    require([r[1] for r in rows] == list(METHODS) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "bad stream oracle")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(expected["Lock"] == tuple(x & 255 for x in INPUTS) and
            all(min(values) >= 0 for values in expected.values()), "reference ownership failure")
    return expected, sites, bodies


def check(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, row in expected.items()
                for x, v in zip(INPUTS, row, strict=True)), "wrong stream result or lock ownership")
    observed = defaultdict(list)
    for target, pc, op, token, entry, owner in dispatch:
        code = int(op, 16)
        if 0x10000 <= code < 0x20000 or code in (0x20000, 0x20001):
            observed[entry, owner, pc].append((target, token))
    roots = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[7].startswith((SYNC, MEMORY))
                 and f.row[7].split("::")[-1] in SLOTS)
    counts = Counter()
    for name, calls in sites.items():
        entry = "Entry::" + name
        wanted = defaultdict(list)
        for _ in INPUTS:
            for index, (owner, pc, member, method) in enumerate(calls * (3 if name == "Alias" else 1)):
                frame = next(roots, None)
                require(frame, "missing stream frame")
                root = entry, caller_hash, owner, pc, member, CORE
                if (name == "Alias" and index not in (2, 3)) or (name == "Flush" and index == 1):
                    token = SLOTS[method][3]
                    require(frame.row == (*root, token, MEMORY + method) and frame.outcome == "return",
                            "wrong direct stream route")
                    wanted[entry, owner, pc].append((MEMORY + method, token))
                    continue
                failed = (name, index) in FAIL
                check_sync(frame, method, root, empty=name == "Empty", failed=failed)
                wanted[entry, owner, pc].append((SYNC + method, SLOTS[method][0]))
                counts[method] += 1
                counts["unwinds"] += int(failed)
        require(all(observed[key] == route for key, route in wanted.items()), "wrong dispatch for " + name)
    require(next(roots, None) is None, "unexpected stream root")
    return counts


def verify(hosts, runtime, out, caller, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    manifest = {**IMAGES, "System.Threading.dll": THREADING}
    images = [runtime / name for name in manifest]
    require(all(digest(p) == manifest[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "SyncOps", source)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")
    expected, sites, bodies = reference(out, caller)

    def run(label, fx, methods=METHODS):
        return capture(hosts, fx, out, caller, label, methods, expected, virtual_calls=SYNC_CALLS)

    normal = run("normal", images)
    counts = check(normal, expected, sites, inputs[caller])
    core = images[1].read_bytes()
    # Only NovaCLR reads temporary altered copies. The reference process has exited.
    for label, name, before, after, case in (
        ("inner", "Flush", "7B311D0004", "7B301D0004", "Flush"),
        ("slot", "Read", "6F35910006", "6F3C910006", "Arrays"),
        ("exit", "WriteByte", "072C0606", "072D0606", "Byte"),
    ):
        body, old, new = bodies[name], bytes.fromhex(before), bytes.fromhex(after)
        require(core.count(body) == 1 and body.count(old) == (2 if label == "inner" else 1), "ambiguous IL")
        with tempfile.TemporaryDirectory(dir=out) as work:
            modified = Path(work) / images[1].name
            modified.write_bytes(core.replace(body, body.replace(old, new, 1)))
            values, calls, frames = run(label, [images[0], modified, images[2]], (case,))
            require(not calls and not frames and all(code == 5 for _, code in values.values()),
                    "expected rejection before execution for " + label)
    require(run("restored", images) == normal, "restored execution drift")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(counts)}, rejected mutations and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "SyncOps")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None, args.source.resolve())
