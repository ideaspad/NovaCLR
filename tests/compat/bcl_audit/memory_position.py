"""TASK-044, .NET 10.0.14 MemoryStream.Position setter, Windows x64.

python -B tests/compat/bcl_audit/memory_position.py --hosts HOSTS --runtime FX --out NEW
Optional --baseline-hosts takes the reader-only build. Both hosts must agree on
all successful rows and rejections. --caller reuses a trusted SDK 10.0.403 build.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from memory_slots import VIRTUAL_CALLS
from external_cases import build
from migration import require

SETTER = "System.IO.MemoryStream::set_Position"
GUARD = "System.ArgumentOutOfRangeException::"
SR = "System.SR::"
# Each outcome is one managed invocation in source order. In Virtual a
# single site sees MemoryStream, Stream.Null, a wrapper and MemoryStream.
PATHS = {
    "Empty": ("ok",), "Beyond": ("ok", "large"), "Negative": ("ok", "negative", "large"),
    "CloseOrder": ("negative", "closed", "closed"), "NegativePayload": ("ok", "negative"),
    "LargePayload": ("ok", "large"), "Virtual": ("ok", "ok"), "Null": (),
    "Window": ("ok", "ok", "ok"), "Grow": ("ok", "ok"),
}
METHODS = {
    "0600943D": SETTER, "0600942D": "System.IO.MemoryStream::EnsureNotClosed",
    "06000CB1": GUARD + "ThrowIfNegative", "06000CA8": GUARD + "ThrowNegative",
    "0600174D": "System.Int64::IsNegative", "06000CA2": GUARD + ".ctor", "06000CA0": GUARD + ".ctor",
    "0600217A": SR + "get_ArgumentOutOfRange_Generic_MustBeNonNegative",
    "06002171": SR + "get_ArgumentOutOfRange_StreamLength",
    "06001F56": SR + "GetResourceString", "06001F58": SR + "Format",
    "06002486": "System.ThrowHelper::ThrowObjectDisposedException_StreamClosed",
    "060022DE": SR + "get_ObjectDisposed_StreamClosed", "06001BF1": "System.ObjectDisposedException::.ctor",
}


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamPosition.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamPosition", code, project)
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
    require(expected["CloseOrder"] == (1112,) * 5 and expected["LargePayload"] == (8702,) * 5 and
            all(v > 0 for v in expected["NegativePayload"]), "payload or precedence oracle drift")
    sites = defaultdict(list)
    bodies = {}
    for row in metadata:
        kind, *parts = row.split("\t")
        if kind == "site":
            name, method, pc, operand, owner, target = parts
            require(owner == "System.IO.Stream" and target == "set_Position", row)
            sites[name].append((method, pc, operand))
        else:
            name, token, signature, code = parts
            require(kind == "target" and METHODS[token].endswith("::" + name), row)
            require(signature == {"0600943D": "2001010A", "06000CB1": "100102011E000E"}[token], row)
            bodies[name] = bytes.fromhex(code)
    require(list(sites) == list(PATHS) and all(len(sites[n]) == (1 if n in ("Null", "Virtual") else len(p))
                                              for n, p in PATHS.items()), "caller sites changed")
    require(set(bodies) == {"set_Position", "ThrowIfNegative"}, "missing CoreLib body")
    return caller, expected, sites, bodies


def check_events(frame, path):
    """Compare each executed nested edge, including the original constrained. IL offset."""
    rows = iter(frame.events())
    top = next(rows)
    require(top.row == frame.row and top.event == "enter", "missing setter entry")

    def expect(edge, action):
        caller, pc, target, *operand = edge
        event = next(rows)
        raw = operand[0] if operand else target
        require(event.event == action and event.row ==
                (frame.row[0], CORE, caller, "IL_" + pc, raw, CORE, target, METHODS[target]), event.row)

    def resource(edge):
        expect(edge, "enter")
        expect((edge[2], "0005", "06001F56"), "service")
        expect(edge, "return")

    guard = ("0600943D", "0006", "06000CB1", "2B0002A6")
    predicate = ("06000CB1", "0001", "0600174D", "0A00024B")
    expect(guard, "enter")
    expect(predicate, "enter")
    expect(predicate, "return")
    if path == "negative":
        negative = ("06000CB1", "0010", "06000CA8", "2B000214")
        expect(negative, "enter")
        resource(("06000CA8", "0007", "0600217A"))
        expect(("06000CA8", "0013", "06001F58"), "service")
        expect(("06000CA8", "0018", "06000CA2"), "service")
        expect(("06000CA8", "001D", "06000CA8", "00000000"), "throw")
        expect(negative, "unwind")
        expect(guard, "unwind")
    else:
        expect(guard, "return")
        check = ("0600943D", "000C", "0600942D")
        expect(check, "enter")
        if path == "closed":
            closed = ("0600942D", "0009", "06002486")
            expect(closed, "enter")
            resource(("06002486", "0001", "060022DE"))
            expect(("06002486", "0006", "06001BF1"), "service")
            expect(("06002486", "000B", "06002486", "00000000"), "throw")
            expect(closed, "unwind")
            expect(check, "unwind")
        else:
            expect(check, "return")
            if path == "large":
                resource(("0600943D", "0026", "06002171"))
                expect(("0600943D", "002B", "06000CA0"), "service")
                expect(("0600943D", "0030", "0600943D", "00000000"), "throw")
    last = next(rows)
    require(last.row == frame.row and last.event == ("return" if path == "ok" else "unwind")
            and next(rows, None) is None, "wrong setter completion")


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result or side effect changed")
    observed = defaultdict(str)
    for name, pc, opcode, token, entry, owner in trace:
        code = int(opcode, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, owner, pc] += "n"
        elif code in (0x20000, 0x20001) and name == SETTER:
            require(token == "0600943D", "wrong dispatch MethodDef")
            observed[entry, owner, pc] += "m"
    actual = iter(f for f in frames if f.row[7] == SETTER)
    count = unwound = 0
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Virtual": "mnnm", "Null": ""}.get(name, "m")
        for owner, pc, operand in calls:
            require(observed[entry, owner, pc] == order * len(INPUTS), f"{entry} {pc} wrong virtual dispatch")
        for _ in INPUTS:
            for (owner, pc, operand), path in zip(calls * order.count("m"), PATHS[name], strict=True):
                frame = next(actual)
                require(frame.row == (entry, caller_hash, owner, pc, operand, CORE, "0600943D", SETTER), frame.row)
                check_events(frame, path)
                count += 1
                unwound += path != "ok"
    require(next(actual, None) is None, "unexpected setter frame")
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
    caller, expected, sites, bodies = reference(out, caller)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")

    def run(label, fx, methods=PATHS, executables=hosts):
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=VIRTUAL_CALLS)

    def check_legacy(result):
        values, _, frames = result
        require(not any(f.row[7] == SETTER for f in frames), "unexpected legacy setter frame")
        failures = {"CloseOrder": 1122, "NegativePayload": -3, "LargePayload": -5}
        for name, vs in expected.items():
            for x, value in zip(INPUTS, vs, strict=True):
                require(values[name, x] == (failures.get(name, value), 0), f"legacy drift {name} {x}")

    if baseline is not None:
        check_legacy(run("baseline", images, executables=baseline))
    result = run("normal", images)
    count, unwound = check_run(result, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    refused(run("missing", images[:1]), "missing implementation")
    refused(run("duplicate", images + images[1:]), "ambiguous implementation")
    check_legacy(run("no-facade", images[1:]))

    # The reference process has exited. Only NovaCLR sees these temporary
    # substitutions on a hash-locked CoreLib copy. All must fail before IL.
    core = images[1].read_bytes()
    for label, target, old, new in (
        ("wrong-store", "set_Position", "7D4F1E0004", "7D501E0004"),  # _length instead of _position
        ("wrong-origin", "set_Position", "7B4E1E0004", "7B511E0004"),  # _capacity
        ("wrong-slot", "ThrowIfNegative", "284B02000A", "284A02000A"),  # INumberBase.IsZero
        ("wrong-prefix", "ThrowIfNegative", "FE162B00001B", "FE162C00001B"),
        ("wrong-helper", "ThrowIfNegative", "281402002B", "281502002B"),  # ThrowNegativeOrZero
    ):
        body = bodies[target]
        before, after = bytes.fromhex(old), bytes.fromhex(new)
        require(core.count(body) == 1 and before in body and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refused(run(label, [images[0], path], ("NegativePayload",)), label)
    require(result == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked setter entries ({unwound} unwinds) "
          "per complete order, mixed receivers, null, metadata and recovery")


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
