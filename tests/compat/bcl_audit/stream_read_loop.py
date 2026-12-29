"""TASK-044, .NET 10.0.14 x64 Stream read loops over an exact MemoryStream.

python -B tests/compat/bcl_audit/stream_read_loop.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE to replace StreamReadLoop.cs.in or --caller DLL for a trusted build of the same case.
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

SPAN, ARRAY, MINIMUM, LOOP = "06009138", "06009139", "0600913A", "0600913B"
ENTRY = {SPAN: "ReadExactly", ARRAY: "ReadExactly", MINIMUM: "ReadAtLeast"}
BASE = "System.IO.Stream::"
READ = ("06009136", "0600943F")
VIRTUAL = VIRTUAL_CALLS | {
    (CORE, LOOP, "IL_000D", READ[0], CORE, READ[1], "System.IO.MemoryStream::Read"),
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
}
PATHS = {
    "Exact": ("full",), "Array": ("full",), "Minimum": ("full",),
    "Short": ("short", "empty"),
    "Eof": ("partial-eof", "eof", "partial-eof", "full"),
    "Empty": ("zero",) * 4,
    "Limits": ("invalid", "invalid", "closed"),
    "InvalidArray": ("invalid",) * 4,
    "Frame": ("full", "short"),
    "Beyond": ("empty", "eof"),
    "Mixed": ("full", "full"),
    "Null": (),
}


def reference(out, source, caller):
    if caller is None:
        caller = compile_caller(out, "StreamReadLoop", source)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    expected = {name: tuple(map(int, values)) for _, name, *values in
                (row.split("\t") for row in proc.stdout.decode().splitlines())}
    require(tuple(expected) == tuple(PATHS) and all(len(v) == len(INPUTS) and min(v) >= 0
            for v in expected.values()), "reference run incomplete or a buffer invariant failed")
    head, loop, *metadata = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    *identity, code = loop.split("\t")
    require(identity == ["loop", LOOP, *READ], "unexpected Stream.Read override")
    sites, signatures = defaultdict(list), {}
    for line in metadata:
        kind, name, owner, pc, operand, method, token, signature = line.split("\t")
        require(kind == "site" and ENTRY.get(token) == method, "wrong read loop overload")
        raw = bytes.fromhex(signature)
        require(signatures.setdefault(token, raw) == raw, "ambiguous caller signature")
        sites[name].append((owner, pc, operand, token))
    require(tuple(sites) == tuple(PATHS) and set(signatures) == set(ENTRY), "missing caller site")
    return caller, expected, sites, signatures, bytes.fromhex(code)


def children(frame):
    require(all(isinstance(x, LinkedFrame) for x in frame.children), "unexpected service on read path")
    return [(x.row[3][3:], x.row[4], x.row[6], x.outcome) for x in frame.children]


def check_path(frame, path):
    token = frame.row[6]
    fault = path in ("partial-eof", "eof", "closed", "invalid")
    outcome = "unwind" if fault else "return"
    require(frame.outcome == outcome, "wrong entry exit")
    validate = "unwind" if path == "invalid" else "return"
    if token == SPAN:
        sequence = [("0004", "0A0000B9", "06001E7A", "return")]
    elif token == ARRAY:
        sequence = [("0003", "06009141", "06009141", validate)]
        if path != "invalid":
            sequence.append(("000C", "2B00083D", "060019D7", "return"))
    else:
        sequence = [("0002", "0A0000B9", "06001E7A", "return"),
                    ("0008", "06009142", "06009142", validate)]
    if path != "invalid":
        sequence.append(({SPAN: "000A", ARRAY: "0013", MINIMUM: "0011"}[token], LOOP, LOOP, outcome))
    require(children(frame) == sequence, f"{frame.row[0]} {path} wrong validation path")
    if path == "invalid":
        return
    loop = frame.children[-1]
    iterations = 0 if path == "zero" else 2 if path in ("short", "partial-eof") else 1
    steps = [("0008", "0A00009B", "06001E8B", "return"),
             ("000D", *READ, "unwind" if path == "closed" else "return")] * iterations
    if path in ("partial-eof", "eof"):
        steps.append(("0019", "06002478", "06002478", "unwind"))
    require(children(loop) == steps, f"{frame.row[0]} {path} wrong read loop")
    for i in range(iterations):
        operation = loop.children[i * 2 + 1]
        moved = [event.row[6] for event in operation.events()
                 if event.event == "enter" and event.row[6] in ("06001E86", "0600036B", "06001EAB")]
        copied = i == 0 and path in ("full", "short", "partial-eof")
        require(moved == (["06001E86", "0600036B", "06001EAB"] if copied else []), "wrong byte transfer")
    if path in ("partial-eof", "eof"):
        error = loop.children[-1]
        entries = [e.row[6] for e in error.events() if e.event == "enter"]
        require(entries == ["06002478", "06002479", "06002275", "0600929D", "06009415", "0600243E",
                            "060005AB", "060005AA", "060006ED", "060005BC", "060005BC", "060005BC"],
                "missing EndOfStreamException construction")


def check_run(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "read result or exception mismatch")
    observed = defaultdict(str)
    for target, pc, operation, token, entry, caller in dispatch:
        code = int(operation, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, caller, pc] += "n"
        if code in (0x20000, 0x20001) and token in ENTRY:
            require(target == BASE + ENTRY[token], "wrong read target")
            observed[entry, caller, pc] += "m"
    actual = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[6] in ENTRY)
    counts = Counter()
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Mixed": "mnnm", "Null": ""}.get(name, "m")
        for caller, pc, _, _ in calls:
            require(observed[entry, caller, pc] == order * len(INPUTS), f"wrong receiver {name} {pc}")
        for _ in INPUTS:
            for (caller, pc, operand, token), path in zip(calls * order.count("m"), PATHS[name], strict=True):
                frame = next(actual)
                require(frame.row == (entry, caller_hash, caller, pc, operand, CORE, token, BASE + ENTRY[token]),
                        "wrong physical read edge")
                check_path(frame, path)
                counts[token, frame.outcome] += 1
    require(next(actual, None) is None, "unexpected read frame")
    return counts


def verify(hosts, runtime, out, source, caller):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    caller, expected, sites, signatures, loop = reference(out, source, caller)
    inputs = {p: digest(p) for p in [caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]}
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
    refused("missing", images[:1], "Exact")
    refused("duplicate", images + images[1:], "Array")
    client = caller.read_bytes()
    for label, token, case, old, new in (
        ("wrong-element", SPAN, "Exact", 5, 4), ("wrong-boolean", MINIMUM, "Minimum", 2, 8)
    ):
        signature = signatures[token]
        require(client.count(signature) == 1 and signature[-1] == old, label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / caller.name
            patched.write_bytes(client.replace(signature, signature[:-1] + bytes([new])))
            (out / (label + ".sha256")).write_text(digest(patched) + "\n", encoding="ascii")
            refused(label, images, case, patched)
    core = images[1].read_bytes()
    require(core.count(loop) == 1, "ambiguous loop")
    for label, offset, before, after in (
        ("wrong-slice", 8, "289B00000A", "28B900000A"),
        ("wrong-read", 13, "6F36910006", "6F3D910006"),
        ("wrong-eof", 25, "2878240006", "2879240006"),
    ):
        old, new = bytes.fromhex(before), bytes.fromhex(after)
        require(loop[offset:offset + len(old)] == old and loop.count(old) == 1 and len(old) == len(new), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / images[1].name
            patched.write_bytes(core.replace(loop, loop.replace(old, new)))
            (out / (label + ".sha256")).write_text(digest(patched) + "\n", encoding="ascii")
            refused(label, [images[0], patched], "Exact")
    require(run("restored", images) == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(counts)} per order, short reads and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "StreamReadLoop")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.source.resolve(), args.caller.resolve() if args.caller else None)
