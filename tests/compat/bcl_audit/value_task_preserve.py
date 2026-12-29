"""TASK-030/038. Exercise both Preserve paths, task identity and completion on .NET 10.0.14."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import sys
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from migration import ROOT, require
from stream_fixture import caller_arguments, compile_caller
from value_task_materialize import route as material_route

sys.path.insert(0, str(ROOT / "tests/compat/priority"))
from async_wait_events import verify_waits

NAME = "ValueTaskPreserve"
CASES = ("Completed", "Inline", "Wide", "Backed", "BackedVoid", "Pool", "PoolVoid",
         "Pending", "PendingVoid", "Fault", "FaultVoid", "Cancel", "CancelVoid",
         "PendingFault", "PendingCancel", "Probe", "ProbeVoid", "ProbeTask")
KEEP, KEEP_VOID = "0600479D", "06004783"
AS_TASK, AS_VOID = "0600479C", "06004782"
READY, DEFAULT = "06004534", "06004777"
SOURCE = "06004784"
COUNTS = {KEEP: 12, KEEP_VOID: 9, AS_TASK: 13, AS_VOID: 17, READY: 5, DEFAULT: 1}


def reference(caller, out):
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "sites.tsv").write_bytes(run.stderr)
    header, *info = run.stderr.decode("utf-8").splitlines()
    path, mvid = header.split("\t")
    require(digest(Path(path)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    image = Path(path).read_bytes()
    bodies, offsets, edges, sites = {}, {}, {}, defaultdict(list)
    for line in info:
        row = line.split("\t")
        if row[0] == "body":
            _, token, pos, code = row
            start, body = int(pos), bytes.fromhex(code)
            require(token not in bodies and body and image[start:start + len(body)] == body,
                    f"wrong reference body {token}")
            bodies[token], offsets[token] = body, start
        elif row[0] == "edge":
            _, token, offset, operand, target, name = row
            pc = int(offset[3:], 16)
            require((token, pc) not in edges and bodies[token][pc] in (0x28, 0x6f, 0x73) and
                    bodies[token][pc + 1:pc + 5] == int(operand, 16).to_bytes(4, "little"), "wrong reference call")
            edges[token, pc] = (operand, target, name)
        else:
            name, token, offset, operand, target, display = row
            sites[name].append((token, offset, operand, target, display))
    require(tuple(sites) == CASES and len(edges) == 53 and len(bodies) == 17, "missing call sites")
    require(Counter(site[3] for group in sites.values() for site in group) == COUNTS, "caller inventory")
    rows = [line.split("\t") for line in run.stdout.decode("ascii").splitlines()]
    require(tuple(r[1] for r in rows) == CASES and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "oracle inventory")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    for index, key in enumerate(CASES, 1):
        witness = tuple(INPUTS) if key.startswith("Probe") else tuple(index * 256 + (x & 255) for x in INPUTS)
        require(expected[key] == witness, f"{key} oracle invariant")
    return expected, sites, bodies, offsets, edges


def route(target, name, x, index, changed):
    """Follow each call through CoreLib. Preserve invokes AsTask and .ctor only for non-null objects."""
    def managed(token, pc):
        return token, pc, "enter"

    def service(token, pc):
        return token, pc, "service"

    if target in (READY, DEFAULT):
        return []
    if target == AS_VOID:
        return [managed(AS_VOID, 0x21)] if name == "Completed" else []
    if target == AS_TASK:
        return material_route("Inline", x, 0, False) if name == "Inline" and not changed else []
    if target == KEEP:
        if name in ("Inline", "Wide", "Probe") and not changed:
            return []
        # Fault consumes its first source, observes the same exception twice,
        # then preserves another source while that one is still pending.
        source = "Pending" if name == "Fault" and index > 0 else name
        children = material_route(source, x, 0, False)
    else:
        require(target == KEEP_VOID, "wrong entry point")
        if name in ("Completed", "ProbeVoid"):
            return []
        children = []
        if name != "BackedVoid":
            children = [service(AS_VOID, 0x16), managed(AS_VOID, 0x1b), service(SOURCE, 7)]
            if name.startswith("Pending"):
                children.extend((managed(SOURCE, 0x7a), service("0600478D", 1), service("0600478D", 0x1d)))
            else:
                children.append(service(SOURCE, 0x17))
                if name == "PoolVoid":
                    children.append(managed(SOURCE, 0x1c))
                elif name == "FaultVoid":
                    children.extend((managed(SOURCE, 0x6b), service("060045AB", 0xa), service("060045AB", 0x11)))
                else:
                    require(name == "CancelVoid", "wrong source")
                    children.extend((service(SOURCE, 0x33), managed(SOURCE, 0x3a), service(SOURCE, 0x40)))
    return [managed(target, 9), *children, managed(target, 14)]


def verify_calls(data, sites, edges, names, caller_hash, core_hash, changed=False):
    _, dispatch, frames = data
    roots = [frame for frame in frames if isinstance(frame, LinkedFrame) and frame.row[6] in COUNTS]
    wanted = []
    for name in names:
        entry = "Entry::" + name
        for token, pc, operand, _, _ in sites[name]:
            calls = [(opcode, arg) for _, loc, opcode, arg, owner, method in dispatch
                     if (loc, owner, method) == (pc, entry, token)]
            require(calls == [("28", operand)] * len(INPUTS), f"{name} {pc} was substituted")
        for x in INPUTS:
            for index, (token, pc, operand, target, display) in enumerate(sites[name]):
                row = (entry, caller_hash, token, pc, operand, core_hash, target, display)
                wanted.append((row, route(target, name, x, index, changed)))
    require(len(roots) == len(wanted), "unexpected call count")
    for frame, (row, sequence) in zip(roots, wanted, strict=True):
        require(frame.row == row and frame.outcome == "return", f"wrong root {row[0]} {row[3]}")
        actual = []
        for event in list(frame.events())[1:-1]:
            require(event.event in ("enter", "return", "service"), f"unexpected child event {event.event}")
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
    expected, sites, bodies, offsets, edges = reference(caller, out)

    def replay(label, deps):
        data = capture(hosts, deps, out, caller, label, CASES, expected)
        require(all(data[0][name, x] == (wanted, 0) for name, values in expected.items()
                    for x, wanted in zip(INPUTS, values, strict=True)), f"{label} behavior mismatch")
        verify_calls(data, sites, edges, CASES, inputs[caller], CORE)
        log = (out / (label + ".managed.tsv")).read_text(encoding="utf-8")
        verify_waits([line.split("\t") for line in log.splitlines()], {"Entry::Fault": ["fault", "observed"] * 5})
        return data

    normal = replay("normal", images)
    require(replay("reverse", images[::-1]) == normal, "order-dependent conversion")
    raw = images[1].read_bytes()

    def mutate(token, pc, before, after):
        original, replacement = bytes.fromhex(before), bytes.fromhex(after)
        require(bodies[token][pc:pc + len(original)] == original and len(original) == len(replacement),
                f"unknown body {token}")
        pos = offsets[token] + pc
        return raw[:pos] + replacement + raw[pos + len(original):]

    for label, key, token, pc, before, after in (
        ("cache", "ProbeTask", READY, 1, "B50F0004", "B60F0004"),
        ("default", "Completed", DEFAULT, 4, "BB040002", "7A040002"),
        ("copy", "Probe", KEEP, 0x16, "EC05001B", "6205001B"),
        ("slot", "ProbeVoid", "06004774", 0x1b, "77100004", "78100004"),
        ("source", "ProbeVoid", SOURCE, 0x18, "BA470006", "B8470006"),
    ):
        with tempfile.TemporaryDirectory(dir=out) as work:
            bad = Path(work) / images[1].name
            bad.write_bytes(mutate(token, pc, before, after))
            values, dispatch, frames = capture(hosts, [images[0], bad], out, caller, label, (key,), expected)
            require(not dispatch and not frames and all(status == 5 for _, status in values.values()),
                    "invalid body entered execution")
            method, offset = sites[key][0][:2]
            phase = "task read" if label == "source" else "awaiter"
            reason = f"0x{method} {offset}: unsupported linked value {phase}"
            for host in ("priority_plain", "bcl_audit_host"):
                require((out / f"{label}.{host}.log").read_text(encoding="utf-8").count(reason) == len(INPUTS),
                        f"{label} failed outside binding")

    # Invert brfalse.s in Preserve. Even inline results now take the Task
    # constructor, so two AsTask calls see one object outside the cache too.
    with tempfile.TemporaryDirectory(dir=out) as work:
        copy = Path(work) / images[1].name
        copy.write_bytes(mutate(KEEP, 6, "2C", "2D"))
        changed = {"Inline": (*expected["Inline"][:3], -4, -4)}
        data = capture(hosts, [images[0], copy], out, caller, "inverted", ("Inline",), changed)
        require(all(data[0]["Inline", x] == (v, 0) for x, v in zip(INPUTS, changed["Inline"], strict=True)),
                "altered Preserve branch did not execute")
        verify_calls(data, sites, edges, ("Inline",), inputs[caller], digest(copy), True)
    require(replay("restored", images) == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 90 rows, 105 Preserve, 150 direct AsTask, 30 direct getters, 10 fault observations, "
          "25 rejected bindings, 5 changed identity checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, NAME)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve(),
           args.caller.resolve() if args.caller else None)
