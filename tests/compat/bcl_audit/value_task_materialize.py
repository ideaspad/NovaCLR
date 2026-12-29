"""TASK-030/038. Verify AsTask bodies, source conversion and task cache identity on Windows x64."""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from migration import require
from stream_fixture import caller_arguments, compile_caller

NAME = "ValueTaskMaterialize"
CASES = ("Inline", "Boundary", "Flag", "Wide", "Zero", "Backed", "BackedFault", "BackedCancel",
         "Pool", "Fault", "Cancel", "Pending", "PendingFault", "PendingCancel", "Probe")
ROOT = "0600479C"
ROOT_NAME = "System.Threading.Tasks.ValueTask`1::AsTask"
SOURCE = "0600479E"
RESULT = "060045AA"


def reference(caller, out):
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "sites.tsv").write_bytes(run.stderr)
    header, *info = run.stderr.decode("utf-8").splitlines()
    path, mvid = header.split("\t")
    require(digest(Path(path)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    bodies, edges, sites = {}, {}, defaultdict(list)
    for line in info:
        row = line.split("\t")
        if row[0] == "body":
            _, _, token, code = row
            require(token not in bodies, "duplicate reference body")
            bodies[token] = bytes.fromhex(code)
        elif row[0] == "edge":
            _, token, offset, operand, target, name = row
            pc = int(offset[3:], 16)
            require((token, pc) not in edges and bodies[token][pc] in (0x28, 0x6f, 0x73) and
                    bodies[token][pc + 1:pc + 5] == int(operand, 16).to_bytes(4, "little"), "wrong reference call")
            edges[token, pc] = (operand, target, name)
        else:
            name, token, offset, operand = row
            sites[name].append((token, offset, operand))
    require(tuple(sites) == CASES and len(edges) == 29, "missing call sites")
    for name in CASES:
        count = 4 if name == "Zero" else 2 if name in ("Flag", "Wide", "Backed") else 1
        require(len(sites[name]) == count, f"{name} caller inventory")
    rows = [line.split("\t") for line in run.stdout.decode("ascii").splitlines()]
    require(tuple(r[1] for r in rows) == CASES and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "oracle inventory")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    for index, key in enumerate(CASES, 1):
        witness = tuple(INPUTS) if key == "Probe" else tuple(index * 256 + (x & 255) for x in INPUTS)
        require(expected[key] == witness, f"{key} oracle invariant")
    return expected, sites, bodies, edges


def route(name, x, index, changed):
    """Expected ordered child calls as (CoreLib caller, IL offset, event kind)."""
    def managed(token, pc):
        return token, pc, "enter"

    def service(token, pc):
        return token, pc, "service"

    promise = service("06004459", 1)
    if name.startswith("Backed"):
        return []
    if name in ("Pool", "Fault", "Cancel") or name.startswith("Pending"):
        sequence = [service(ROOT, 0x24), managed(ROOT, 0x29), service(SOURCE, 7)]
        if name.startswith("Pending"):
            return sequence + [managed(SOURCE, 0x7a), managed("060047A7", 1), promise, service("060047A7", 0x1d)]
        sequence.append(service(SOURCE, 0x17))
        if name == "Fault":
            return sequence + [managed(SOURCE, 0x6b), managed("060045AC", 0xa), promise, service("060045AC", 0x11)]
        if name == "Cancel":
            return sequence + [managed(SOURCE, 0x33), promise, managed(SOURCE, 0x3a), service(SOURCE, 0x40)]
        sequence.append(managed(SOURCE, 0x1c))
    else:
        sequence = [managed(ROOT, 0x10)]
    sequence.extend(managed(RESULT, pc) for pc in (0x13, 0x1d, 0x22))
    if name == "Flag":
        return sequence
    sequence.extend(managed(RESULT, pc) for pc in (0x46, 0x50, 0x55))
    if name in ("Wide", "Zero"):
        allocate = x != 0 if name == "Wide" else index % 2 == 1
    elif name == "Boundary":
        allocate = changed or x != 0
    else:
        allocate = name != "Probe" and not -1 <= x <= 8
    if name in ("Wide", "Zero"):
        sequence.append(service(RESULT, 0x77))
    if allocate:
        sequence.extend((managed(RESULT, 0xe7), service("0600445B", 0xc)))
    return sequence


def verify_calls(data, sites, edges, names, caller_hash, core_hash, changed=False):
    _, dispatch, frames = data
    roots = [frame for frame in frames if isinstance(frame, LinkedFrame) and frame.row[6] == ROOT]
    wanted = []
    for name in names:
        entry = "Entry::" + name
        for token, pc, operand in sites[name]:
            calls = [(opcode, arg) for _, loc, opcode, arg, owner, method in dispatch
                     if (loc, owner, method) == (pc, entry, token)]
            require(calls == [("28", operand)] * len(INPUTS), f"{name} {pc} was substituted")
        for x in INPUTS:
            for index, (token, pc, operand) in enumerate(sites[name]):
                row = (entry, caller_hash, token, pc, operand, core_hash, ROOT, ROOT_NAME)
                wanted.append((row, route(name, x, index, changed)))
    require(len(roots) == len(wanted), "unexpected AsTask count")
    for frame, (row, sequence) in zip(roots, wanted, strict=True):
        require(frame.row == row and frame.outcome == "return", f"wrong root {row[0]} {row[3]}")
        actual = []
        for event in list(frame.events())[1:-1]:
            require(event.event in ("enter", "return", "service"), f"unexpected AsTask event {event.event}")
            if event.event != "return":
                actual.append((event.row, event.event))
        expected = []
        for token, pc, kind in sequence:
            operand, target, name = edges[token, pc]
            expected.append(((row[0], core_hash, token, f"IL_{pc:04X}", operand, core_hash, target, name), kind))
        require(actual == expected, f"wrong helper, method, IL site or order for {row[0]} {row[3]}")


def verify(hosts, runtime, out, source, caller):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    if caller is None:
        caller = compile_caller(out, NAME, source)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, bodies, edges = reference(caller, out)

    def replay(label, deps):
        data = capture(hosts, deps, out, caller, label, CASES, expected)
        require(all(data[0][name, x] == (wanted, 0) for name, values in expected.items()
                    for x, wanted in zip(INPUTS, values, strict=True)), f"{label} behavior mismatch")
        verify_calls(data, sites, edges, CASES, inputs[caller], CORE)
        return data

    normal = replay("normal", images)
    require(replay("reverse", images[::-1]) == normal, "order-dependent conversion")
    raw = images[1].read_bytes()
    result, helper = bodies[RESULT], bodies[SOURCE]
    require(images[1].name == "System.Private.CoreLib.dll" and raw.count(result) == raw.count(helper) == 1,
            "ambiguous materialization bodies")
    require(result[0] == 2 and helper[7:12] == bytes.fromhex("6FC714000A") and
            helper[0x6b:0x70] == bytes.fromhex("28C80A002B"), "wrong factory or helper call")
    for label, code, patch in (
        ("stack", result, b"\x26" + result[1:]),
        ("source", helper, helper[:8] + bytes.fromhex("C814000A") + helper[12:]),
        ("factory", helper, helper[:0x6c] + bytes.fromhex("C70A002B") + helper[0x70:]),
    ):
        with tempfile.TemporaryDirectory(dir=out) as work:
            bad = Path(work) / images[1].name
            bad.write_bytes(raw.replace(code, patch))
            values, dispatch, frames = capture(hosts, [images[0], bad], out, caller, label, ("Probe",), expected)
            require(not dispatch and not frames and all(status == 5 for _, status in values.values()),
                    "invalid conversion entered execution")
            method, offset, _ = sites["Probe"][0]
            reason = f"0x{method} {offset}: unsupported linked value task read"
            for host in ("priority_plain", "bcl_audit_host"):
                require((out / f"{label}.{host}.log").read_text(encoding="utf-8").count(reason) == len(INPUTS),
                        f"{label} failed outside the AsTask binding")

    # Keep the IL valid and narrow Task.FromResult's cache range by one. Only
    # input zero (which maps to 8) changes identity and takes the allocating arm.
    require(result.count(b"\x1f\x0a\x34") == 1, "unknown cache bound")
    with tempfile.TemporaryDirectory(dir=out) as work:
        copy = Path(work) / images[1].name
        copy.write_bytes(raw.replace(result, result.replace(b"\x1f\x0a\x34", b"\x1f\x09\x34")))
        changed = {"Boundary": (-2, *expected["Boundary"][1:])}
        data = capture(hosts, [images[0], copy], out, caller, "narrow", ("Boundary",), changed)
        require(all(data[0]["Boundary", x] == (v, 0) for x, v in zip(INPUTS, changed["Boundary"], strict=True)),
                "altered cache branch did not execute")
        verify_calls(data, sites, edges, ("Boundary",), inputs[caller], digest(copy), True)
    require(replay("restored", images) == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 75 rows, 105 AsTask calls, 30 source conversions, 15 rejected bindings, 5 cache-bound checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, NAME)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve(),
           args.caller.resolve() if args.caller else None)
