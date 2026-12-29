"""TASK-044, .NET 10.0.14 MemoryStream.Read(byte[], int, int), Windows x64.

python -B tests/compat/bcl_audit/memory_read.py --hosts HOSTS --runtime FX --out NEW
Optional --baseline-hosts takes the Z114 build. Both hosts must agree on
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
from sync_slots import SLOTS as SYNC_SLOTS, SYNC, SYNC_CALLS, check_sync

READ = "System.IO.MemoryStream::Read"
THROW = "System.ThrowHelper::"
SR = "System.SR::"
# Every item is an actual managed invocation. The two other receivers at
# Mixed's single call site must take a distinct dispatch path.
PATHS = {
    "ShortRead": ("ok",), "LongRead": ("copy", "ok"),
    "Invalid": ("null", "offset", "count", "closed"),
    "ShortOverlap": ("ok",), "LargeOverlap": ("copy",),
    "Empty": ("ok", "ok", "ok"), "Partial": ("copy", "ok", "ok"),
    "NullTarget": (), "Mixed": ("ok", "ok", "ok"), "BadCount": ("count", "count"),
    "BadBuffer": ("null",), "BadOffset": ("offset",), "Rewind": ("copy", "ok"),
}
METHODS = {
    "0600943E": READ, "06009141": "System.IO.Stream::ValidateBufferArguments",
    "0600942D": "System.IO.MemoryStream::EnsureNotClosed", "06000363": "System.Buffer::BlockCopy",
    "06002473": THROW + "ThrowArgumentNullException", "06002476": THROW + "ThrowArgumentOutOfRangeException",
    "060024B3": THROW + "GetArgumentOutOfRangeException", "060024BD": THROW + "GetArgumentName",
    "060024BE": THROW + "GetResourceString", "06002486": THROW + "ThrowObjectDisposedException_StreamClosed",
    "06000C95": "System.ArgumentNullException::.ctor", "06000CA0": "System.ArgumentOutOfRangeException::.ctor",
    "06002163": SR + "get_ArgumentOutOfRange_NeedNonNegNum", "060020C5": SR + "get_Argument_InvalidOffLen",
    "06001F56": SR + "GetResourceString", "060022DE": SR + "get_ObjectDisposed_StreamClosed",
    "06001BF1": "System.ObjectDisposedException::.ctor",
}
SIGNATURES = {"0600943E": "2003081D050808", "06009141": "0003011D050808", "060024B3": "00021283DC118790118794"}


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamRead.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamRead", code, project)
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
    require(expected["Invalid"] == tuple(1111 + (x & 3) * 10000 for x in INPUTS)
            and expected["BadCount"] == (166166,) * 5, "argument or precedence drift")
    sites = defaultdict(list)
    bodies = {}
    for row in metadata:
        kind, *parts = row.split("\t")
        if kind == "site":
            name, method, pc, operand, owner, target = parts
            require(owner == "System.IO.Stream" and target == "Read", row)
            sites[name].append((method, pc, operand))
        else:
            name, token, signature, code = parts
            require(kind == "target" and METHODS[token].endswith("::" + name), row)
            require(signature == SIGNATURES[token], row)
            bodies[name] = bytes.fromhex(code)
    require(list(sites) == list(PATHS) and all(len(sites[n]) == (1 if n in ("NullTarget", "Mixed") else len(p))
                                              for n, p in PATHS.items()), "caller sites changed")
    require(set(bodies) == {"Read", "ValidateBufferArguments", "GetArgumentOutOfRangeException"}, "missing CoreLib body")
    return caller, expected, sites, bodies


def check_events(frame, path):
    """Compare each executed nested edge, including the original IL offset."""
    rows = iter(frame.events())
    top = next(rows)
    require(top.row == frame.row and top.event == "enter", "missing Read entry")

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

    validate = ("0600943E", "0003", "06009141")
    expect(validate, "enter")
    if path == "null":
        null = ("06009141", "0005", "06002473")
        label = ("06002473", "0001", "060024BD")
        expect(null, "enter")
        expect(label, "enter")
        expect(label, "return")
        expect(("06002473", "0006", "06000C95"), "service")
        expect(("06002473", "000B", "06002473", "00000000"), "throw")
        expect(null, "unwind")
        expect(validate, "unwind")
    elif path in ("offset", "count"):
        offset = path == "offset"
        fail = ("06009141", "0012" if offset else "0025", "06002476")
        create = ("06002476", "0002", "060024B3")
        label = ("060024B3", "0001", "060024BD")
        message = ("060024B3", "0007", "060024BE")
        expect(fail, "enter")
        expect(create, "enter")
        expect(label, "enter")
        expect(label, "return")
        expect(message, "enter")
        resource(("060024BE", "0199" if offset else "01A5", "06002163" if offset else "060020C5"))
        expect(message, "return")
        expect(("060024B3", "000C", "06000CA0"), "service")
        expect(create, "return")
        expect(("06002476", "0007", "06002476", "00000000"), "throw")
        expect(fail, "unwind")
        expect(validate, "unwind")
    else:
        expect(validate, "return")
        check = ("0600943E", "0009", "0600942D")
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
            if path == "copy":
                expect(("0600943E", "005D", "06000363"), "service")
    last = next(rows)
    outcome = "return" if path in ("ok", "copy") else "unwind"
    require(last.row == frame.row and last.event == outcome and next(rows, None) is None, "wrong Read completion")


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
        elif code in (0x20000, 0x20001) and name == READ:
            require(token == "0600943E", "wrong dispatch MethodDef")
            observed[entry, owner, pc] += "m"
    actual = iter(f for f in frames if f.row[7] in (READ, SYNC + "Read"))
    count = unwound = 0
    for name, calls in sites.items():
        entry = "Entry::" + name
        order = {"Mixed": "mnsm", "NullTarget": ""}.get(name, "m")
        for owner, pc, operand in calls:
            require(observed[entry, owner, pc] == order * len(INPUTS), f"{entry} {pc} wrong virtual dispatch")
        for _ in INPUTS:
            visits = ((route, site) for route in order if route != "n" for site in calls)
            for (route, (owner, pc, operand)), path in zip(visits, PATHS[name], strict=True):
                frame = next(actual)
                root = entry, caller_hash, owner, pc, operand, CORE
                if route == "s":
                    frame = check_sync(frame, "Read", root)
                else:
                    require(frame.row == (*root, "0600943E", READ), frame.row)
                check_events(frame, path)
                count += 1
                unwound += path not in ("ok", "copy")
    require(next(actual, None) is None, "unexpected Read frame")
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
        require(not any(f.row[7] == READ for f in frames), "unexpected legacy read frame")
        overlap = (-1434396321, 1049670207, -197484673, -1434396321, -197484673)
        failures = {"Invalid": tuple(1811 + (x & 3) * 10000 for x in INPUTS), "ShortOverlap": overlap,
                    "BadCount": (-3,) * 5, "BadBuffer": (226387,) * 5, "BadOffset": (565378,) * 5}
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

    # Corrupt temporary copies only after the reference process exits.
    # Both the short and bulk source substitutions supply an actual byte[]
    # with writable provenance in place of the read-only stream buffer.
    core = images[1].read_bytes()
    for label, target, old, new in (
        ("wrong-store", "Read", "7D4F1E0004", "7D501E0004"),
        ("short-source", "Read", "027B4D1E0004027B4F1E00040758", "030000000000027B4F1E00040758"),
        ("copy-source", "Read", "027B4D1E0004027B4F1E00040304", "030000000000027B4F1E00040304"),
        ("wrong-destination", "Read", "03040758027B", "02040758027B"),
        ("wrong-length", "ValidateBufferArguments", "046E028E6903", "046E038E6903"),
        ("wrong-ctor", "GetArgumentOutOfRangeException", "73A00C0006", "73950C0006"),
    ):
        body = bodies[target]
        before, after = bytes.fromhex(old), bytes.fromhex(new)
        require(core.count(body) == 1 and body.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            # The unprojectable field is rejected by binding. The remaining
            # graph mutations are ill-typed and rejected by stack verification.
            status = 5 if label == "wrong-store" else 3
            refused(run(label, [images[0], path], ("ShortRead",)), label, status)
    require(result == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked array reads ({unwound} unwinds) "
          "per complete order, overlap, mixed receivers, null, metadata and recovery")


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
