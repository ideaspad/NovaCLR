"""TASK-044, .NET 10.0.14 x64. Audit the concrete Stream byte-span overrides.

python -B tests/compat/bcl_audit/memory_stream_span.py --hosts HOSTS --runtime FX --out NEW --source MemoryStreamSpan.cs
Use --caller DLL to reuse a trusted build of the same C# case. Nonzero indicates a discrepancy.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from linked_events import LinkedFrame
from memory_slots import VIRTUAL_CALLS
from migration import require


SLOTS = {
    "Read": ("06009136", "0600943F", "2001081511871C0105"),
    "Write": ("0600913D", "0600944A", "200101151187000105"),
}
TARGETS = {"System.IO.MemoryStream::" + name: slot[1] for name, slot in SLOTS.items()}
PATHS = {
    "SlotRead": ("read",),
    "SlotWrite": ("write",),
    "Partial": ("read", "empty", "empty"),
    "Fixed": ("write",),
    "Overlap": ("read", "write"),
    "Expand": ("grow", "read"),
    "Gap": ("gap", "gap", "empty"),
    "Recovery": ("fixed", "write", "denied", "closed", "closed"),
    "Mixed": ("read", "write") * 2,
    "Frame": ("grow", "read"),
    "LongAlias": ("read", "write"),
    "Overflow": ("write", "overflow", "grow"),
    "Null": (),
}
FAULTS = {"fixed", "denied", "closed", "overflow"}
TYPE_SLOT = ("06000ACC", "IL_0001", "06000ACD", "06000880", "System.RuntimeType::IsValueTypeImpl")
VIRTUAL_EDGES = VIRTUAL_CALLS | {(CORE, *TYPE_SLOT[:3], CORE, *TYPE_SLOT[3:])}


def reference(out, source, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}\n', encoding="utf-8")
        project = "<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>" + PROJECT
        caller = build(out / "caller", "MemoryStreamSpan", source.read_text(encoding="utf-8"), project)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    expected = {name: tuple(map(int, values)) for _, name, *values in
                (row.split("\t") for row in proc.stdout.decode().splitlines())}
    require(tuple(expected) == tuple(PATHS) and all(len(v) == len(INPUTS) for v in expected.values()),
            "missing oracle cases")
    require(expected["Recovery"] == tuple(30303232 ^ x for x in INPUTS), "reference exception drift")
    require(all(v >= 0 for k, values in expected.items() if k not in ("Gap", "Recovery") for v in values),
            "reference invariant failed")
    head, *metadata = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003",
            "unexpected reference CoreLib")
    require(tuple(metadata.pop(0).split("\t")) == ("type", *TYPE_SLOT), "unexpected RuntimeType virtual slot")
    sites, bodies, signatures = defaultdict(list), {}, {}
    for line in metadata:
        kind, name, *row = line.split("\t")
        if kind == "slot":
            require(name not in bodies and tuple(row[:3]) == SLOTS[name], "unexpected Stream override")
            bodies[name] = bytes.fromhex(row[3])
        else:
            owner, pc, operand, target, slot, signature = row
            require(kind == "site" and slot == SLOTS[target][0], "wrong caller slot")
            raw = bytes.fromhex(signature)
            require(signatures.setdefault(target, raw) == raw and raw[:5] == bytes.fromhex(SLOTS[target][2])[:5]
                    and raw[-2:] == bytes([1, 5]), "unexpected caller signature")
            sites[name].append((owner, pc, operand, target))
    require(set(bodies) == set(SLOTS) and tuple(sites) == tuple(PATHS), "missing call sites")
    return caller, expected, sites, bodies, signatures


def check_frame(frame, path):
    require(frame.outcome == ("unwind" if path in FAULTS else "return"), "wrong stream exit")
    # Capture the physical IL edges, including service boundaries. Constructors
    # and CopyTo must be managed frames and each copy must reach SpanHelpers.
    children = [(e.row[3][3:], e.row[6], e.outcome if isinstance(e, LinkedFrame) else e.event)
                for e in frame.children]
    expected = [("0001", "060006EB", "service"), ("000B", "06000A81", "service"),
                ("0010", "06000B36", "return"), ("0020", "0600942D", "unwind" if path == "closed" else "return")]
    if path in ("read", "empty"):
        expected += [("0034", "06001E7A", "return"), ("0039", "06000675", "return")]
        if path == "read":
            expected += [("0052", "06001E75", "return"), ("005B", "06001E86", "return")]
    elif path != "closed":
        expected += [("0026", "0600942E", "unwind" if path == "denied" else "return")]
        if path != "denied":
            expected += [("0033", "06001CDA", "return")]
        if path in ("grow", "fixed"):
            expected += [("006C", "06009430", "unwind" if path == "fixed" else "return")]
        if path == "gap":
            expected += [("008C", "06000287", "service")]
        if path == "overflow":
            expected += [("003E", "06002288", "return"), ("0043", "06009415", "service"),
                         ("0048", "0600944A", "throw")]
        if path not in FAULTS:
            expected += [("00A8", "06001CDA", "return"), ("00AD", "06001E75", "return"),
                         ("00B2", "06001CE5", "return")]
    require(children == expected, f"{frame.row[0]} {path} {children}")
    if path in ("read", "write", "grow", "gap"):
        ctor = frame.children[-2]
        require(any(e.event == "enter" and e.row[1:] == (CORE, *TYPE_SLOT[:3], CORE, *TYPE_SLOT[3:])
                    for e in ctor.events()), "missing RuntimeType.IsValueTypeImpl")
        copy = frame.children[-1]
        moves = [e.row[6] for e in copy.events() if e.event == "enter" and
                 e.row[7] in ("System.Buffer::Memmove", "System.SpanHelpers::Memmove")]
        require(moves == ["0600036B", "06001EAB"], "missing managed byte movement")


def check_run(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result, position, buffer or exception mismatch")
    observed = defaultdict(str)
    for target, pc, operation, token, entry, caller in dispatch:
        code = int(operation, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, caller, pc] += "n"
        if code in (0x20000, 0x20001) and target in TARGETS:
            require(token == TARGETS[target], "wrong stream dispatch")
            observed[entry, caller, pc] += "m"
    actual = iter(f for f in frames if isinstance(f, LinkedFrame) and f.row[7] in TARGETS)
    count = Counter()
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Mixed": "mnnm", "Null": ""}.get(name, "m")
        for caller, pc, _, _ in calls:
            require(observed[entry, caller, pc] == order * len(INPUTS), f"wrong receiver {name} {pc}")
        for _ in INPUTS:
            for (caller, pc, operand, target), path in zip(calls * order.count("m"), PATHS[name], strict=True):
                frame = next(actual)
                require(frame.row == (entry, caller_hash, caller, pc, operand, CORE,
                                     SLOTS[target][1], "System.IO.MemoryStream::" + target), "wrong physical edge")
                check_frame(frame, path)
                count[target, frame.outcome] += 1
    require(next(actual, None) is None, "extra stream frame")
    return count


def verify(hosts, runtime, out, source, caller):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    caller, expected, sites, bodies, signatures = reference(out, source, caller)
    inputs = {p: digest(p) for p in [caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")

    def run(label, fx, methods=PATHS, client=caller):
        return capture(hosts, fx, out, client, label, methods, expected, virtual_calls=VIRTUAL_EDGES)

    def refused(label, fx, case, client=caller):
        values, dispatch, frames = run(label, fx, (case,), client)
        require(not dispatch and not frames and all(code == 5 for _, code in values.values()),
                label + " did not fail before execution")

    normal = run("normal", images)
    result = check_run(normal, expected, sites, inputs[caller])
    require(result == check_run(run("reverse", images[::-1]), expected, sites, inputs[caller]), "order changed")
    refused("missing", images[:1], "SlotRead")
    refused("duplicate", images + images[1:], "SlotWrite")
    # Change only the caller's TypeRef. The implementation image is intact,
    # so the identity test cannot pass solely because of a CoreLib hash check.
    client = caller.read_bytes()
    for method, other in (("Read", "Write"), ("Write", "Read")):
        label = "bad-caller-" + method.lower()
        src = signatures[method]
        dst = src[:5] + signatures[other][5:]
        require(src != dst and len(src) == len(dst) and client.count(src) == 1, label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / caller.name
            patched.write_bytes(client.replace(src, dst))
            (out / (label + ".sha256")).write_text(digest(patched) + "\n", encoding="ascii")
            refused(label, images, "Slot" + method, patched)
    # The locked CoreLib dependency must be declined before a stream operation
    # can mutate _position, _length or a caller buffer. Never execute test
    # copies of CoreLib in the CLR driving the independent oracle.
    original = images[1].read_bytes()
    for label, method, case, before, after in (
        ("wrong-read-type", "Read", "SlotRead", "D000090002", "D0CA080002"),
        ("wrong-read-copy", "Read", "SlotRead", "284D15000A", "284C04000A"),
        ("wrong-write-copy", "Write", "SlotWrite", "284C04000A", "284D15000A"),
        ("wrong-write-field", "Write", "SlotWrite", "7D4F1E0004", "7D501E0004"),
    ):
        body = bodies[method]
        src, dst = bytes.fromhex(before), bytes.fromhex(after)
        require(body.count(src) == 1 and original.count(body) == 1 and len(src) == len(dst), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            patched = Path(work) / images[1].name
            patched.write_bytes(original.replace(body, body.replace(src, dst)))
            (out / (label + ".sha256")).write_text(digest(patched) + "\n", encoding="ascii")
            refused(label, [images[0], patched], case)
    require(run("restored", images) == normal, "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(result)} per order, aliasing, growth and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--caller", type=Path)
    inputs.add_argument("--source", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.source.resolve() if args.source else None, args.caller.resolve() if args.caller else None)
