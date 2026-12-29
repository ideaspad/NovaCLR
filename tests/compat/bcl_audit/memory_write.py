"""TASK-044, .NET 10.0.14 MemoryStream.Write and WriteByte, Windows x64.

python -B tests/compat/bcl_audit/memory_write.py --hosts HOSTS --runtime FX --out NEW
--baseline-hosts accepts the pre-write Z154 hosts. --caller reuses a trusted build.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from memory_read import METHODS as BUFFER_METHODS
from memory_slots import SLOTS, VIRTUAL_CALLS
from migration import require
from sync_slots import SLOTS as SYNC_SLOTS, SYNC, SYNC_CALLS, check_sync
from linked_events import parse_events

STREAM = "System.IO.MemoryStream::"
SR = "System.SR::"
BODIES = {
    "Write": ("06009449", "2003011D050808", "0703080208"),
    "WriteByte": ("0600944D", "20010105", "0703080208"),
    "EnsureCapacity": ("06009430", "20010208", "070108"),
    "EnsureWriteable": ("0600942E", "200001", "-"),
    "set_Capacity": ("0600943A", "20010108", "07011D05"),
}
TARGETS = {STREAM + name: BODIES[name][0] for name in ("Write", "WriteByte")}
METHODS = {
    **BUFFER_METHODS, **{value[0]: STREAM + name for name, value in BODIES.items()},
    "0600942C": STREAM + "get_CanWrite", "0600943B": STREAM + "get_Length",
    "06009439": STREAM + "get_Capacity", "06000667": "System.Math::Max",
    "06000287": "System.Array::Clear", "06001ACE": "System.NotSupportedException::.ctor",
    "06009415": "System.IO.IOException::.ctor", "06002288": SR + "get_IO_StreamTooLong",
    "060022BB": SR + "get_NotSupported_MemStreamNotExpandable", "060022D4": SR + "get_NotSupported_UnwritableStream",
    "06002483": "System.ThrowHelper::ThrowNotSupportedException_UnwritableStream",
}
PATHS = {
    "Window": ("ok", "ok"), "Expand": ("grow", "preserve"),
    "GrowSource": ("ok", "preserve"), "Alias": ("copy", "copy"),
    "Large": ("large",), "Sparse": ("zero",) * 3, "Last": ("last", "ok"),
    "Fixed": ("fixed", "fixed", "ok"), "Denied": ("denied", "denied"),
    "Closed": ("closed", "closed", "null"), "BadArgs": ("null", "offset", "count", "count", "ok"),
    "TooLong": ("long", "ok"), "MaxByte": ("overflow", "ok"), "Mixed": ("ok",) * 6, "Null": (),
}
FAIL = {"null", "offset", "count", "closed", "denied", "long", "overflow", "fixed"}


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamWrite.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamWrite", code, project)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *metadata = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003",
            "wrong reference CoreLib")
    expected = {name: tuple(map(int, values)) for _, name, *values in
                (row.split("\t") for row in proc.stdout.decode().splitlines())}
    require(tuple(expected) == tuple(PATHS) and all(len(v) == len(INPUTS) for v in expected.values()),
            "incomplete oracle")
    require(expected["Closed"] == (13030,) * 5 and expected["MaxByte"] == tuple(42000 + (x & 255) for x in INPUTS)
            and expected["Fixed"] == expected["Denied"] == tuple(3232000 + (x & 255) for x in INPUTS),
            "exception oracle drift")
    sites = defaultdict(list)
    bodies = {}
    slots = set()
    for row in metadata:
        kind, *parts = row.split("\t")
        if kind == "body":
            name, token, sig, locals_sig, code = parts
            require(BODIES[name] == (token, sig, locals_sig) and name not in bodies, row)
            bodies[name] = bytes.fromhex(code)
        elif kind == "site":
            name, method, pc, operand, target, sig = parts
            require(STREAM + target in TARGETS and sig == BODIES[target][1], row)
            sites[name].append((method, pc, operand, STREAM + target))
        elif kind == "slot":
            slots.add(tuple(parts))
        else:
            raise ValueError(row)
    require(slots == SLOTS and set(bodies) == set(BODIES), "slot or method drift")
    require(tuple(sites) == tuple(PATHS) and all(len(sites[n]) == (2 if n in ("Mixed", "Null") else len(p))
                                                  for n, p in PATHS.items()), "caller sites changed")
    return caller, expected, sites, bodies


def check_events(frame, path):
    """Verify every edge, including the raw virtual operands and effective overrides."""
    rows = iter(frame.events())
    top = next(rows)
    root = TARGETS[frame.row[7]]
    single = root == "0600944D"
    require(top.row == frame.row and top.event == "enter" and frame.row[6] == root, "write entry missing")

    def emit(owner, pc, token, event, operand=None):
        row = next(rows)
        require(row.event == event and row.row == (frame.row[0], CORE, owner, "IL_" + pc, operand or token,
                                                    CORE, token, METHODS[token]), row)

    def call(owner, pc, target, operand=None):
        emit(owner, pc, target, "enter", operand)
        emit(owner, pc, target, "return", operand)

    def resource(owner, pc, target):
        emit(owner, pc, target, "enter")
        emit(target, "0005", "06001F56", "service")
        emit(owner, pc, target, "return")

    def throwing(owner, pc):
        emit(owner, pc, owner, "throw", "00000000")

    invalid = path in ("null", "offset", "count")
    if not single:
        check = "06009141"
        emit(root, "0003", check, "enter")
        if path == "null":
            emit(check, "0005", "06002473", "enter")
            call("06002473", "0001", "060024BD")
            emit("06002473", "0006", "06000C95", "service")
            throwing("06002473", "000B")
            emit(check, "0005", "06002473", "unwind")
        elif invalid:
            offset = path == "offset"
            pc = "0012" if offset else "0025"
            emit(check, pc, "06002476", "enter")
            emit("06002476", "0002", "060024B3", "enter")
            call("060024B3", "0001", "060024BD")
            emit("060024B3", "0007", "060024BE", "enter")
            resource("060024BE", "0199" if offset else "01A5", "06002163" if offset else "060020C5")
            emit("060024B3", "0007", "060024BE", "return")
            emit("060024B3", "000C", "06000CA0", "service")
            emit("06002476", "0002", "060024B3", "return")
            throwing("06002476", "0007")
            emit(check, pc, "06002476", "unwind")
        emit(root, "0003", check, "unwind" if invalid else "return")
    if not invalid:
        pos = "0001" if single else "0009"
        emit(root, pos, "0600942D", "enter")
        if path == "closed":
            emit("0600942D", "0009", "06002486", "enter")
            resource("06002486", "0001", "060022DE")
            emit("06002486", "0006", "06001BF1", "service")
            throwing("06002486", "000B")
            emit("0600942D", "0009", "06002486", "unwind")
        emit(root, pos, "0600942D", "unwind" if path == "closed" else "return")
    if not invalid and path != "closed":
        pos = "0007" if single else "000F"
        emit(root, pos, "0600942E", "enter")
        call("0600942E", "0001", "0600942C", "06009104")
        if path == "denied":
            emit("0600942E", "0008", "06002483", "enter")
            resource("06002483", "0000", "060022D4")
            emit("06002483", "0005", "06001ACE", "service")
            throwing("06002483", "000A")
            emit("0600942E", "0008", "06002483", "unwind")
        emit(root, pos, "0600942E", "unwind" if path == "denied" else "return")
    if path == "long":
        resource(root, "0021", "06002288")
        emit(root, "0026", "06009415", "service")
        throwing(root, "002B")
    if path in ("grow", "large", "preserve", "fixed", "last"):
        pos = "003D" if single else "004F"
        capacity, setter = "06009430", "0600943A"
        emit(root, pos, capacity, "enter")
        outcome = "unwind" if path == "fixed" else "return"
        if path != "last":
            call(capacity, "001E", "06000667")
            emit(capacity, "0057", setter, "enter")
            emit(setter, "0003", "0600943B", "enter", "06009107")
            call("0600943B", "0001", "0600942D")
            emit(setter, "0003", "0600943B", "return", "06009107")
            call(setter, "001B", "0600942D")
            if path == "fixed":
                emit(setter, "002A", "06009439", "enter")
                call("06009439", "0001", "0600942D")
                emit(setter, "002A", "06009439", "return")
                resource(setter, "0031", "060022BB")
                emit(setter, "0036", "06001ACE", "service")
                throwing(setter, "003B")
            elif path == "preserve":
                emit(setter, "0070", "06000363", "service")
            emit(capacity, "0057", setter, outcome)
        emit(root, pos, capacity, outcome)
    if path in ("zero", "overflow"):
        emit(root, "0062" if single else "006F", "06000287", "service")
        if path == "overflow":
            throwing(root, "0062")
    if path in ("copy", "large"):
        emit(root, "00B9", "06000363", "service")
    last = next(rows)
    outcome = "unwind" if path in FAIL else "return"
    require(last.row == frame.row and last.event == outcome and next(rows, None) is None, "wrong write completion")


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result or side effect changed")
    observed = defaultdict(str)
    for name, pc, opcode, token, entry, owner in trace:
        code = int(opcode, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, owner, pc] += "n"
        elif code in (0x20000, 0x20001) and name.startswith(SYNC):
            require(SYNC_SLOTS[name[len(SYNC):]][0] == token, "wrong SyncStream override")
            observed[entry, owner, pc] += "s"
        elif code in (0x20000, 0x20001) and name in TARGETS:
            require(token == TARGETS[name], "wrong write dispatch MethodDef")
            observed[entry, owner, pc] += "m"
    actual = iter(f for f in frames if f.row[7] in TARGETS or f.row[7].startswith(SYNC))
    count = unwound = 0
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Mixed": "mnsm", "Null": ""}.get(name, "m")
        for owner, pc, operand, method in calls:
            require(observed[entry, owner, pc] == order * len(INPUTS), f"{entry} {pc} wrong receiver")
        for _ in INPUTS:
            visits = ((route, site) for route in order if route != "n" for site in calls)
            for (route, (owner, pc, operand, method)), path in zip(visits, PATHS[name], strict=True):
                frame = next(actual)
                root = entry, caller_hash, owner, pc, operand, CORE
                if route == "s":
                    frame = check_sync(frame, method[len(STREAM):], root)
                else:
                    require(frame.row == (*root, TARGETS[method], method), frame.row)
                check_events(frame, path)
                count += 1
                unwound += path in FAIL
    require(next(actual, None) is None, "unexpected write frame")
    return count, unwound


def verify_virtual_rows(frames, targets=TARGETS):
    # Mutations of complete frame pairs must fail even if nesting is intact.
    for caller, pc, slot, target, name in SLOTS:
        rows = next([list(e.row) + [e.event] for e in f.events()] for f in frames
                    if f.row[7] in targets and any(e.row[2:5] == (caller, pc, slot) for e in f.events()))
        require(list(parse_events(rows, virtual_calls=VIRTUAL_CALLS)), "missing verified virtual call")
        for position, value in ((3, "IL_00FF"), (4, "06009103"), (6, "0600942B")):
            changed = [row.copy() for row in rows]
            for row in changed:
                if row[2:5] == [caller, pc, slot]:
                    require(row[6:8] == [target, STREAM + name], "wrong override identity")
                    row[position] = value
            try:
                list(parse_events(changed, virtual_calls=VIRTUAL_CALLS))
            except ValueError:
                continue
            raise ValueError("accepted corrupted local slot evidence")


def refused(result, label, status=5):
    values, trace, frames = result
    require(not trace and not frames and all(code == status for _, code in values.values()),
            label + " did not fail before execution")


def verify(hosts, runtime, out, caller, baseline):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    caller, expected, sites, bodies = reference(out, caller)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")

    def run(label, fx, methods=PATHS, executables=hosts):
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=VIRTUAL_CALLS | SYNC_CALLS)

    def check_legacy(result):
        values, _, frames = result
        require(not any(f.row[7] in TARGETS for f in frames), "unexpected legacy writer")
        failed = {"Fixed": 3434000, "Denied": 3434000, "Closed": 13232, "BadArgs": 46111000,
                  "TooLong": 19000, "MaxByte": 1019000}
        for name, vs in expected.items():
            for x, v in zip(INPUTS, vs, strict=True):
                old = failed[name] + (0 if name == "Closed" else x & 255) if name in failed else v
                require(values[name, x] == (old, 0), f"legacy drift {name} {x}")

    if baseline is not None:
        check_legacy(run("baseline", images, executables=baseline))
    result = run("normal", images)
    count, unwound = check_run(result, expected, sites, inputs[caller])
    verify_virtual_rows(result[2])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    refused(run("missing", images[:1]), "missing implementation")
    refused(run("duplicate", images + images[1:]), "ambiguous implementation")
    check_legacy(run("no-facade", images[1:]))

    # Only temporary test images read by NovaCLR. The reference process has exited.
    core = images[1].read_bytes()
    for label, target, old, new, status in (
        ("wrong-slot", "EnsureWriteable", "6F04910006", "6F03910006", 5),
        ("wrong-base", "set_Capacity", "6F07910006", "6F04910006", 5),
        ("wrong-element", "set_Capacity", "8D09010002", "8D08010002", 3),
        ("wrong-store", "WriteByte", "7D4F1E0004", "7D511E0004", 5),
        ("wrong-source", "Write", "0304027B4D1E0004", "0204027B4D1E0004", 3),
        ("wrong-buffer", "set_Capacity", "067D4D1E00042B", "067D511E00042B", 3),
        ("wrong-clear", "WriteByte", "2887020006", "2886020006", 5),
    ):
        body = bodies[target]
        if target == "EnsureWriteable":
            # This short body is shared by two types. Include the preceding
            # EnsureNotClosed body and both tiny headers in the pinned image.
            body = bytes.fromhex("3E027B551E00042D061428862400062A3A") + body
        before, after = bytes.fromhex(old), bytes.fromhex(new)
        require(core.count(body) == 1 and body.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refused(run(label, [images[0], path], ("Window",)), label, status)
    require(result == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked writes ({unwound} unwinds) per order, "
          "real growth, overlap, clear, exceptions, mixed receivers, slots and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--caller", type=Path)
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None)
