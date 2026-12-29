"""TASK-044, .NET 10.0.14 MemoryStream.Seek, Windows x64.

python -B tests/compat/bcl_audit/memory_seek.py --hosts HOSTS --runtime FX --out NEW
Optional --baseline-hosts takes the NY5r build with the earlier MemoryStream
readers and setter, before Seek. --caller reuses a trusted SDK 10.0.403 build.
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

SEEK = "System.IO.MemoryStream::Seek"
SR = "System.SR::"
PATHS = {
    "Origins": ("ok",) * 3, "Limits": ("large",) * 3, "Back": ("back",) * 3,
    "Invalid": ("invalid",), "UpperEdge": ("ok",) * 3,
    "FailAndRecover": ("back", "large", "invalid", "ok"),
    "Rewind": ("ok",) * 3, "Closed": ("closed",) * 2, "NullTarget": (),
    "Mixed": ("ok",) * 2, "Sparse": ("ok",) * 3, "Empty": ("ok",) * 3,
}
METHODS = {
    "06009445": SEEK, "06009446": SEEK + "Core", "0600942D": "System.IO.MemoryStream::EnsureNotClosed",
    "06002486": "System.ThrowHelper::ThrowObjectDisposedException_StreamClosed",
    "06000C87": "System.ArgumentException::.ctor", "06000CA0": "System.ArgumentOutOfRangeException::.ctor",
    "06009415": "System.IO.IOException::.ctor", "06001BF1": "System.ObjectDisposedException::.ctor",
    "06001F56": SR + "GetResourceString", "060022DE": SR + "get_ObjectDisposed_StreamClosed",
    "060020CC": SR + "get_Argument_InvalidSeekOrigin", "06002171": SR + "get_ArgumentOutOfRange_StreamLength",
    "06002284": SR + "get_IO_SeekBeforeBegin",
}
SIGNATURES = {"06009445": ("20020A0A11A44C", "07020A08"), "06009446": ("20020A0A08", "070108")}


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamSeek.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamSeek", code, project)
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
    require(expected["Invalid"] == (201,) * 5 and expected["Back"] == (767679,) * 5 and
            expected["Limits"] == tuple(2111 + (x & 1) * 10000 for x in INPUTS), "seek oracle drift")
    sites = defaultdict(list)
    bodies = {}
    pair = None
    for row in metadata:
        kind, *parts = row.split("\t")
        if kind == "enum":
            pair = bytes.fromhex(parts[0])
            require(len(pair) == 7 and pair[:4] == bytes.fromhex("00020811") and pair[5] == 17 and
                    pair[4] != pair[6] and all(0 < pair[i] < 128 and pair[i] % 4 == 1 for i in (4, 6)),
                    "expected two distinct one-byte TypeRef slots")
        elif kind == "site":
            name, method, pc, operand, owner, target, sig = parts
            require(owner == "System.IO.Stream" and target == "Seek" and pair is not None and
                    bytes.fromhex(sig) == bytes([32, 2, 10, 10, 17, pair[4]]), row)
            sites[name].append((method, pc, operand))
        else:
            name, token, signature, locals_sig, code = parts
            require(kind == "target" and METHODS[token].endswith("::" + name), row)
            require((signature, locals_sig) == SIGNATURES[token], row)
            bodies[name] = bytes.fromhex(code)
    require(list(sites) == list(PATHS) and all(len(sites[n]) == (1 if n in ("NullTarget", "Mixed") else len(p))
                                              for n, p in PATHS.items()), "caller sites changed")
    require(set(bodies) == {"Seek", "SeekCore"}, "missing CoreLib body")
    return caller, expected, sites, bodies, pair


def check_events(frame, path):
    """Compare each executed nested edge, including the original IL offset."""
    rows = iter(frame.events())
    top = next(rows)
    require(top.row == frame.row and top.event == "enter", "missing Seek entry")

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

    check = ("06009445", "0001", "0600942D")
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
        if path == "invalid":
            resource(("06009445", "0037", "060020CC"))
            expect(("06009445", "003C", "06000C87"), "service")
            expect(("06009445", "0041", "06009445", "00000000"), "throw")
        else:
            nested = ("06009445", "0045", "06009446")
            expect(nested, "enter")
            if path == "large":
                resource(("06009446", "0010", "06002171"))
                expect(("06009446", "0015", "06000CA0"), "service")
                expect(("06009446", "001A", "06009446", "00000000"), "throw")
            elif path == "back":
                resource(("06009446", "0036", "06002284"))
                expect(("06009446", "003B", "06009415"), "service")
                expect(("06009446", "0040", "06009446", "00000000"), "throw")
            expect(nested, "return" if path == "ok" else "unwind")
    last = next(rows)
    outcome = "return" if path == "ok" else "unwind"
    require(last.row == frame.row and last.event == outcome and next(rows, None) is None, "wrong Seek completion")


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[name, x] == (v, 0) for name, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result or side effect changed")
    observed = defaultdict(str)
    for name, pc, opcode, token, entry, owner in trace:
        code = int(opcode, 16)
        if 0x10000 <= code < 0x20000:
            observed[entry, owner, pc] += "n"
        elif code in (0x20000, 0x20001) and name == SEEK:
            require(token == "06009445", "wrong dispatch MethodDef")
            observed[entry, owner, pc] += "m"
    actual = iter(f for f in frames if f.row[7] == SEEK)
    count = unwound = 0
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Mixed": "mnnm", "NullTarget": ""}.get(name, "m")
        for owner, pc, operand in calls:
            require(observed[entry, owner, pc] == order * len(INPUTS), f"{entry} {pc} wrong virtual dispatch")
        for _ in INPUTS:
            for (owner, pc, operand), path in zip(calls * order.count("m"), PATHS[name], strict=True):
                frame = next(actual)
                require(frame.row == (entry, caller_hash, owner, pc, operand, CORE, "06009445", SEEK), frame.row)
                check_events(frame, path)
                count += 1
                unwound += path != "ok"
    require(next(actual, None) is None, "unexpected Seek frame")
    return count, unwound


def refused(result, label, expected_status=5):
    values, trace, frames = result
    require(not trace and not frames and all(status == expected_status for _, status in values.values()),
            label + " did not fail before execution")


def verify(hosts, runtime, out, caller, baseline):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    caller, expected, sites, bodies, pair = reference(out, caller)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")

    def run(label, fx, methods=PATHS, executables=hosts):
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=VIRTUAL_CALLS)

    def check_legacy(result):
        values, _, frames = result
        require(not any(f.row[7] == SEEK for f in frames), "unexpected legacy Seek frame")
        failures = {
            "Limits": tuple(2999 + (x & 1) * 10000 for x in INPUTS),
            "Back": (191922,) * 5, "Invalid": (-2,) * 5,
            "FailAndRecover": tuple(46560000 + (x & 255) for x in INPUTS),
            "Closed": tuple(3232 + (x & 3) * 10000 for x in INPUTS),
        }
        for name, vs in expected.items():
            for x, value in zip(INPUTS, failures.get(name, vs), strict=True):
                require(values[name, x] == (value, 0), f"legacy drift {name} {x}")

    if baseline is not None:
        check_legacy(run("baseline", images, executables=baseline))
    result = run("normal", images)
    count, unwound = check_run(result, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    refused(run("missing", images[:1]), "missing implementation")
    refused(run("duplicate", images + images[1:]), "ambiguous implementation")
    check_legacy(run("no-facade", images[1:]))

    # The two TypeRefs identify distinct Int32 enums in System.Runtime.
    # The reference process has exited. Mutate only a private test copy.
    before = bytes([32, 2, 10, 10, 17, pair[4]])
    after = before[:-1] + pair[6:7]
    data = caller.read_bytes()
    require(data.count(before) == 1, "ambiguous caller signature")
    with tempfile.TemporaryDirectory(dir=out) as work:
        other = Path(work) / caller.name
        other.write_bytes(data.replace(before, after))
        (out / "wrong-enum.sha256").write_text(digest(other) + "\n", encoding="ascii")
        refused(capture(hosts, images, out, other, "wrong-enum", ("Origins",), expected), "wrong enum")

    core = images[1].read_bytes()
    for label, target, old, new, status in (
        ("wrong-store", "SeekCore", "7D4F1E0004", "7D501E0004", 5),
        ("wrong-origin", "Seek", "7B4E1E0004", "7B511E0004", 5),
        ("wrong-base", "SeekCore", "7B4E1E00046A32", "7B501E00046A32", 5),
        ("wrong-local", "Seek", "030A0445", "040A0445", 3),
        ("wrong-helper", "Seek", "2846940006", "282D940006", 3),
        ("wrong-constructor", "SeekCore", "7315940006", "73A00C0006", 3),
    ):
        body = bodies[target]
        before, after = bytes.fromhex(old), bytes.fromhex(new)
        require(core.count(body) == 1 and body.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refused(run(label, [images[0], path], ("Origins",)), label, status)
    require(result == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked seeks ({unwound} unwinds) "
          "per complete order, origin, boundaries, mixed receivers, null, enum and recovery")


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
