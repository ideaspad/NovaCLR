"""TASK-044, .NET 10.0.14 MemoryStream.SetLength and Capacity, Windows x64.

python -B tests/compat/bcl_audit/memory_length.py --hosts HOSTS --runtime FX --out NEW
--baseline-hosts accepts the Z190 hosts. --caller reuses a trusted build.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from memory_array import SNAPSHOT_CALLS
from memory_slots import SLOTS, STREAM
from memory_write import METHODS as WRITE_METHODS, verify_virtual_rows
from migration import require

BODIES = {
    "SetLength": ("06009447", "2001010A", "070108", "06009134"),
    "set_Capacity": ("0600943A", "20010108", "07011D05", "0600943A"),
    "EnsureWriteable": ("0600942E", "200001", "-", "0600942E"),
    "EnsureCapacity": ("06009430", "20010208", "070108", "06009430"),
}
TARGETS = {STREAM + name: BODIES[name][0] for name in ("SetLength", "set_Capacity")}
METHODS = {
    **WRITE_METHODS, "06009447": STREAM + "SetLength",
    "06002171": "System.SR::get_ArgumentOutOfRange_StreamLength",
    "0600216E": "System.SR::get_ArgumentOutOfRange_SmallCapacity",
    "060002BC": "System.Array::Empty",
}
PATHS = {
    "Window": ("ok", "clear", "ok"), "Grow": ("grow", "preserve"),
    "Capacity": ("clear", "same", "preserve", "preserve"), "Empty": ("ok", "empty", "same", "grow"),
    "Fixed": ("sameFixed", "small", "fixed", "fixed", "ok"),
    "ReadOnly": ("range", "denied", "denied", "sameFixed"), "Bounds": ("range", "range", "origin", "fixed"),
    "Closed": ("range", "denied", "closed"), "Reopen": ("clear", "ok", "clear"),
    "Stale": ("clear", "ok", "clear"), "Mixed": ("ok", "clear"), "Null": (),
}
FAIL = {"range", "denied", "origin", "fixed", "closed", "small"}


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamLength.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamLength", code, project)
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
    require(expected["Fixed"] == tuple(3232060 ^ (x & 255) for x in INPUTS)
            and expected["ReadOnly"] == tuple(3232087 ^ x for x in INPUTS)
            and expected["Bounds"] == (32878787,) * 5 and expected["Closed"] == tuple(3032087 ^ x for x in INPUTS),
            "exception type, parameter, message or state drift")
    sites = defaultdict(list)
    bodies = {}
    slots = set()
    for row in metadata:
        kind, *parts = row.split("\t")
        if kind == "body":
            name, token, sig, locals_sig, base, code = parts
            require(BODIES[name] == (token, sig, locals_sig, base) and name not in bodies, row)
            bodies[name] = bytes.fromhex(code)
        elif kind == "site":
            name, method, pc, operand, owner, target, sig = parts
            require(owner == ("System.IO.Stream" if target == "SetLength" else "System.IO.MemoryStream"), row)
            require(STREAM + target in TARGETS and sig == BODIES[target][1], row)
            sites[name].append((method, pc, operand, STREAM + target))
        elif kind == "slot":
            slots.add(tuple(parts))
        else:
            raise ValueError(row)
    require(slots == SLOTS and set(bodies) == set(BODIES), "slot or method drift")
    require(tuple(sites) == tuple(PATHS) and all(len(sites[n]) == {"Mixed": 1, "Null": 2}.get(n, len(p))
                                                  for n, p in PATHS.items()), "caller sites changed")
    return caller, expected, sites, bodies


def check_events(frame, path):
    """Verify every edge, including the raw virtual operands and effective overrides."""
    rows = iter(frame.events())
    top = next(rows)
    root = TARGETS[frame.row[7]]
    require(top.row == frame.row and top.event == "enter" and frame.row[6] == root, "stream entry missing")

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

    setter, grow = "0600943A", "06009430"

    def capacity():
        emit(setter, "0003", "0600943B", "enter", "06009107")
        emit("0600943B", "0001", "0600942D", "enter")
        if path == "closed":
            emit("0600942D", "0009", "06002486", "enter")
            resource("06002486", "0001", "060022DE")
            emit("06002486", "0006", "06001BF1", "service")
            throwing("06002486", "000B")
            emit("0600942D", "0009", "06002486", "unwind")
        outcome = "unwind" if path == "closed" else "return"
        emit("0600943B", "0001", "0600942D", outcome)
        emit(setter, "0003", "0600943B", outcome, "06009107")
        if path == "closed":
            return
        if path == "small":
            resource(setter, "000F", "0600216E")
            emit(setter, "0014", "06000CA0", "service")
            throwing(setter, "0019")
            return
        call(setter, "001B", "0600942D")
        if path in ("sameFixed", "fixed"):
            emit(setter, "002A", "06009439", "enter")
            call("06009439", "0001", "0600942D")
            emit(setter, "002A", "06009439", "return")
            if path == "fixed":
                resource(setter, "0031", "060022BB")
                emit(setter, "0036", "06001ACE", "service")
                throwing(setter, "003B")
        elif path == "preserve":
            emit(setter, "0070", "06000363", "service")
        elif path == "empty":
            emit(setter, "007F", "060002BC", "service", "2B00025B")

    if root == setter:
        capacity()
    elif path == "range":
        resource(root, "0013", "06002171")
        emit(root, "0018", "06000CA0", "service")
        throwing(root, "001D")
    else:
        emit(root, "001F", "0600942E", "enter")
        call("0600942E", "0001", "0600942C", "06009104")
        if path == "denied":
            emit("0600942E", "0008", "06002483", "enter")
            resource("06002483", "0000", "060022D4")
            emit("06002483", "0005", "06001ACE", "service")
            throwing("06002483", "000A")
            emit("0600942E", "0008", "06002483", "unwind")
        emit(root, "001F", "0600942E", "unwind" if path == "denied" else "return")
        if path == "origin":
            resource(root, "0039", "06002171")
            emit(root, "003E", "06000CA0", "service")
            throwing(root, "0043")
        elif path != "denied":
            emit(root, "0050", grow, "enter")
            outcome = "unwind" if path == "fixed" else "return"
            if path in ("grow", "preserve", "fixed"):
                call(grow, "001E", "06000667")
                emit(grow, "0057", setter, "enter")
                capacity()
                emit(grow, "0057", setter, outcome)
            emit(root, "0050", grow, outcome)
            if path == "clear":
                emit(root, "0074", "06000287", "service")
    last = next(rows)
    outcome = "unwind" if path in FAIL else "return"
    require(last.row == frame.row and last.event == outcome and next(rows, None) is None, "wrong stream completion")


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result or side effect changed")
    observed = defaultdict(str)
    for name, pc, opcode, token, entry, owner in trace:
        code = int(opcode, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, owner, pc] += "n"
        elif code in (0x20000, 0x20001) and name in TARGETS:
            require(token == TARGETS[name], "wrong stream dispatch MethodDef")
            observed[entry, owner, pc] += "m"
    actual = iter(f for f in frames if f.row[7] in TARGETS)
    count = unwound = 0
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Mixed": "mnnm", "Null": ""}.get(name, "m")
        for owner, pc, operand, method in calls:
            require(observed[entry, owner, pc] == order * len(INPUTS), f"{entry} {pc} wrong receiver")
        for _ in INPUTS:
            for (owner, pc, operand, method), path in zip(calls * order.count("m"), PATHS[name], strict=True):
                frame = next(actual)
                require(frame.row == (entry, caller_hash, owner, pc, operand, CORE, TARGETS[method], method), frame.row)
                check_events(frame, path)
                count += 1
                unwound += path in FAIL
    require(next(actual, None) is None, "unexpected stream frame")
    return count, unwound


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
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=SNAPSHOT_CALLS)

    def check_legacy(result):
        values, _, frames = result
        require(not any(f.row[7] in TARGETS for f in frames), "unexpected legacy setter")
        failed = {"Fixed": 3434056, "ReadOnly": 3434056, "Closed": 3264056, "Bounds": 34565656}
        for name, vs in expected.items():
            for x, v in zip(INPUTS, vs, strict=True):
                mask = {"Fixed": x & 255, "Bounds": 0}.get(name, x)
                old = failed[name] ^ mask if name in failed else v
                require(values[name, x] == (old, 0), f"legacy drift {name} {x}")

    if baseline is not None:
        check_legacy(run("baseline", images, executables=baseline))
    result = run("normal", images)
    count, unwound = check_run(result, expected, sites, inputs[caller])
    verify_virtual_rows(result[2], TARGETS)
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
        ("wrong-store", "SetLength", "7D501E0004", "7D511E0004", 5),
        ("wrong-origin", "SetLength", "027B4E1E0004596A", "027B511E0004596A", 5),
        ("wrong-clear", "SetLength", "2887020006", "2886020006", 5),
        ("wrong-helper", "SetLength", "2830940006", "282D940006", 3),
        ("wrong-buffer", "set_Capacity", "067D4D1E00042B", "067D511E00042B", 3),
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
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked calls ({unwound} unwinds) per order, "
          "growth, truncation, clear, capacity, exceptions, receiver isolation, slots and recovery")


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
