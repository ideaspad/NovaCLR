"""TASK-044, Windows x64 .NET 10.0.14 MemoryStream virtual dispatch and execution.

python -B tests/compat/bcl_audit/memory_stream.py --hosts HOSTS --runtime FX --out NEW
Add --baseline-hosts HOSTS_WITHOUT_STREAM_IL for the pre-migration comparison. SDK 10.0.403 builds the
caller once. --caller can reuse a trusted build of MemoryStreamCases.cs.in.
Both hosts must agree on successful calls and on rejections before execution.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from memory_position import check_events
from memory_seek import check_events as check_seek
from memory_array import SNAPSHOT_CALLS, check_snapshot
from memory_write import check_events as check_write
from migration import require
from sync_slots import SLOTS as SYNC_SLOTS, SYNC, SYNC_CALLS, check_sync

STREAM = "System.IO.MemoryStream::"
FLAGS = {"get_CanRead", "get_CanSeek", "get_CanWrite"}
TARGETS = {
    "get_CanRead": "0600942A", "get_CanSeek": "0600942B", "get_CanWrite": "0600942C",
    "get_Capacity": "06009439", "get_Length": "0600943B", "get_Position": "0600943C",
    "ReadByte": "06009442", "set_Position": "0600943D", "Seek": "06009445", "WriteByte": "0600944D",
}
# Shared calls GetBuffer and Closed takes a snapshot. Their bodies have
# dedicated metadata checks in memory_buffer.py and memory_array.py.
DISPATCH = {**TARGETS, "GetBuffer": "06009433", "ToArray": "06009448"}
VISITS = {"Attributes": 3, "Window": 6, "Expand": 8, "End": 5, "Closed": 7, "Mixed": 3,
          "Wrapped": 3, "Null": 3, "Shared": 7, "VirtualRead": 3, "Message": 1}
# MemoryStream, Stream.Null, Stream.Synchronized and the same MemoryStream.
SLOTS = {"Mixed": "mnnm", "VirtualRead": "mnmnm", "Null": ""}
THROW = "System.ThrowHelper::ThrowObjectDisposedException_StreamClosed"
RESOURCE = "System.SR::get_ObjectDisposed_StreamClosed"
CHECK = STREAM + "EnsureNotClosed"


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamCases.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamCases", code, project)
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
    require(tuple(expected) == tuple(VISITS) and all(len(v) == len(INPUTS) for v in expected.values()),
            "incomplete oracle")
    require(expected["Closed"] == tuple(730000 + (x & 255) for x in INPUTS) and
            expected["Message"] == tuple(-2146232798 ^ x for x in INPUTS), "closed stream oracle drift")
    sites = defaultdict(list)
    il = {}
    fields = {}
    for row in metadata:
        kind, *parts = row.split("\t")
        if kind == "site":
            name, method, pc, operand, owner, target = parts
            if target not in DISPATCH:
                continue
            memory = target in ("get_Capacity", "GetBuffer", "ToArray")
            declaration = "System.IO.MemoryStream" if memory else "System.IO.Stream"
            require(owner == declaration, "wrong declared slot")
            sites[name].append((method, pc, operand, target))
        elif kind == "target":
            name, method, signature, code = parts
            require(method == TARGETS.get(name, "0600942D"), name)
            tag = "02" if name in FLAGS else "0A" if name in ("get_Length", "get_Position") else (
                "01" if name == "EnsureNotClosed" else "08")
            signatures = {"set_Position": "2001010A", "Seek": "20020A0A11A44C", "WriteByte": "20010105"}
            expected_signature = signatures.get(name, "2000" + tag)
            require(signature == expected_signature, "target signature drift")
            il[name] = bytes.fromhex(code)
        elif kind == "field":
            name, token, field_type = parts
            fields[name] = int(token, 16).to_bytes(4, "little"), field_type
        else:
            raise ValueError(row)
    require({k: len(v) for k, v in sites.items()} == VISITS, "caller site drift")
    require(set(il) == set(TARGETS) | {"EnsureNotClosed"}, "target set drift")
    return caller, expected, sites, il, fields


def check_call(frame, target, outcome):
    rows = list(frame.events())
    require(frame.outcome == outcome, "incorrect stream call outcome")
    if target == "set_Position":
        check_events(frame, "ok")
        return
    if target == "Seek":
        check_seek(frame, "ok")
        return
    if target == "WriteByte":
        check_write(frame, "ok" if frame.row[0] == "Entry::Shared" else "grow")
        return
    if target == "ToArray":
        check_snapshot(frame)
        return
    if target == "GetBuffer":
        require([e.event for e in rows] == ["enter", "return"] and all(e.row == frame.row for e in rows),
                "unexpected exposed GetBuffer path")
        return
    if target in FLAGS:
        require(not frame.children, "unexpected capability helper")
        return
    check = (TARGETS[target], "IL_0001", "0600942D", "0600942D", CHECK)
    inside = [(check, "enter")]
    if outcome == "unwind":
        throw = ("0600942D", "IL_0009", "06002486", "06002486", THROW)
        resource = ("06002486", "IL_0001", "060022DE", "060022DE", RESOURCE)
        inside.extend([
            (throw, "enter"), (resource, "enter"),
            (("060022DE", "IL_0005", "06001F56", "06001F56", "System.SR::GetResourceString"), "service"),
            (resource, "return"),
            (("06002486", "IL_0006", "06001BF1", "06001BF1", "System.ObjectDisposedException::.ctor"), "service"),
            (("06002486", "IL_000B", "00000000", "06002486", THROW), "throw"),
            (throw, "unwind"),
        ])
    inside.append((check, outcome))
    require(len(rows) == len(inside) + 2, "missing or unexpected nested events")
    for event, (edge, action) in zip(rows[1:-1], inside, strict=True):
        caller, pc, operand, method, name = edge
        require(event.event == action and event.row ==
                (frame.row[0], CORE, caller, pc, operand, CORE, method, name), event.row)


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "return or side-effect difference")
    observed = defaultdict(str)
    for name, pc, opcode, token, entry, owner in trace:
        code = int(opcode, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, owner, pc] += "n"
        elif code in (0x20000, 0x20001) and name.startswith(SYNC):
            require(SYNC_SLOTS[name[len(SYNC):]][0] == token, "wrong SyncStream override")
            observed[entry, owner, pc] += "s"
        elif code in (0x20000, 0x20001) and name.startswith(STREAM):
            require(DISPATCH[name[len(STREAM):]] == token, "wrong dispatch MethodDef")
            observed[entry, owner, pc] += "m"
    actual = iter(f for f in frames if f.row[7].startswith((STREAM, SYNC)))
    count = 0
    unwound = 0
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = SLOTS.get(name, "m")
        def routes(target):
            return "mnmsm" if name == "VirtualRead" and target == "ReadByte" else order

        for owner, pc, operand, target in calls:
            require(observed[entry, owner, pc] == routes(target) * len(INPUTS), f"{entry} {pc} wrong virtual dispatch")
        for _ in INPUTS:
            for index in range(len(order)):
                for owner, pc, operand, target in calls:
                    route = routes(target)[index]
                    if route == "n":
                        continue
                    frame = next(actual)
                    root = entry, caller_hash, owner, pc, operand, CORE
                    if route == "s":
                        frame = check_sync(frame, target, root)
                    else:
                        require(frame.row == (*root, DISPATCH[target], STREAM + target), frame.row)
                    failed = name == "Message" or (name == "Closed" and
                                                   target not in ("WriteByte", "ToArray") and pc != calls[-1][1])
                    check_call(frame, target, "unwind" if failed else "return")
                    count += 1
                    unwound += failed
    require(next(actual, None) is None, "unexpected MemoryStream frame")
    return count, unwound


def refused(result, label):
    values, trace, frames = result
    require(not trace and not frames and all(status == 5 for _, status in values.values()),
            label + " did not fail before execution")


def verify(hosts, runtime, out, caller, baseline):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    caller, expected, sites, il, fields = reference(out, caller)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")

    def run(label, fx, methods=VISITS, executables=hosts):
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=SNAPSHOT_CALLS | SYNC_CALLS)

    def check_legacy(result):
        values, _, frames = result
        require(not any(f.row[7].startswith(STREAM) for f in frames), "unexpected legacy stream frame")
        for name, vs in expected.items():
            for x, value in zip(INPUTS, vs, strict=True):
                legacy = 732000 + (x & 255) if name == "Closed" else -1 if name == "Message" else value
                require(values[name, x] == (legacy, 0), f"legacy drift {name} {x}")

    if baseline is not None:
        check_legacy(run("baseline", images, executables=baseline))
    result = run("normal", images)
    count, unwound = check_run(result, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    refused(run("missing", images[:1]), "missing implementation")
    refused(run("duplicate", images + images[1:]), "ambiguous implementation")
    # The pre-existing path remains available without a facade. Its message
    # difference is recorded separately, never counted as managed execution.
    check_legacy(run("no-facade", images[1:]))

    # Corrupt only a temporary, hash-locked image read by NovaCLR. The .NET
    # reference process has already finished and never receives this input.
    core = images[1].read_bytes()
    for label, target, case, opcode, original, wrong in (
        ("wrong-flag", "get_CanWrite", "Attributes", b"\x7b", "_writable", "_isOpen"),
        ("wrong-read", "get_Position", "End", b"\x7b", "_position", "_capacity"),
        ("wrong-write", "ReadByte", "Window", b"\x7d", "_position", "_length"),
    ):
        body = il[target]
        old, new = fields[original], fields[wrong]
        require(core.count(body) == 1 and old[1] == new[1] and body.count(opcode + old[0]) == 1, label)
        changed = body.replace(opcode + old[0], opcode + new[0])
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, changed))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refused(run(label, [images[0], path], (case,)), label)
    require(result == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked public MemoryStream entries "
          f"({unwound} unwinds) per complete order, mixed receivers, null, metadata and recovery")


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
