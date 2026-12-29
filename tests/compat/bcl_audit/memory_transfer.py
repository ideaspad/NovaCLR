"""TASK-044, .NET 10.0.14 MemoryStream.WriteTo and both CopyTo forms, Windows x64.

python -B tests/compat/bcl_audit/memory_transfer.py --hosts HOSTS --runtime FX --out NEW
--baseline-hosts accepts Z248. --caller reuses a trusted build.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from linked_events import LinkedFrame, parse_events
from memory_slots import SLOTS as WRITE_SLOTS, STREAM
from memory_write import METHODS as WRITE_METHODS, check_events as check_write
from migration import require

BASE = "System.IO.Stream::"
BODIES = {
    "MemoryStream.WriteTo": ("0600944E", "20010112A328", "-", "0600944E"),
    "MemoryStream.CopyTo": ("06009443", "20020112A32808", "07020808", "0600910F"),
    "MemoryStream.InternalEmulateRead": ("06009438", "20010808", "070108", "06009438"),
    "MemoryStream.EnsureWriteable": ("0600942E", "200001", "-", "0600942E"),
    "MemoryStream.set_Capacity": ("0600943A", "20010108", "07011D05", "0600943A"),
    "Stream.CopyTo": ("0600910E", "20010112A328", "-", "0600910E"),
    "Stream.GetCopyBufferSize": ("06009114", "200008", "0704080A0A0A", "06009114"),
    "Stream.ValidateCopyToArguments": ("06009143", "00020112A32808", "-", "06009143"),
    "Type.op_Inequality": ("06000B36", "00020212832C12832C", "-", "06000B36"),
    "Type.op_Equality": ("06000B35", "00020212832C12832C", "-", "06000B35"),
}
SLOTS = WRITE_SLOTS | {
    ("0600944E", "IL_002B", "0600913C", "06009449", "Write"),
    ("06009443", "IL_0050", "0600913C", "06009449", "Write"),
    ("0600910E", "IL_0008", "0600910F", "06009443", "CopyTo"),
    ("06009114", "IL_0007", "06009105", "0600942B", "get_CanSeek"),
    ("06009114", "IL_000F", "06009107", "0600943B", "get_Length"),
    ("06009114", "IL_0016", "06009108", "0600943C", "get_Position"),
    ("06009143", "IL_0017", "06009104", "0600942C", "get_CanWrite"),
    ("06009143", "IL_001F", "06009103", "0600942A", "get_CanRead"),
}
VIRTUAL_CALLS = frozenset((CORE, caller, pc, slot, CORE, target, STREAM + name)
                          for caller, pc, slot, target, name in SLOTS)
NULL_STREAM = "System.IO.Stream+NullStream::"
VIRTUAL_CALLS |= frozenset((CORE, caller, pc, slot, CORE, target, NULL_STREAM + name)
                           for caller, pc, slot, target, name in (
                               ("0600944E", "IL_002B", "0600913C", "06009165", "Write"),
                               ("06009443", "IL_0050", "0600913C", "06009165", "Write"),
                               ("06009143", "IL_0017", "06009104", "06009152", "get_CanWrite")))
TARGETS = {STREAM + "WriteTo": "0600944E", STREAM + "CopyTo": "06009443", BASE + "CopyTo": "0600910E"}
DECLARATIONS = {
    ("System.IO.MemoryStream", "WriteTo", "2001011239"): STREAM + "WriteTo",
    ("System.IO.Stream", "CopyTo", "200201123908"): STREAM + "CopyTo",
    ("System.IO.Stream", "CopyTo", "2001011239"): BASE + "CopyTo",
}
PATHS = {
    "Whole": ("copy",), "Tail": ("ok",), "DefaultSize": ("grow", "eof"),
    "Overlap": ("copy", "copy"), "Self": ("preserve", "copy"), "Beyond": ("eof", "eof", "grow"),
    "Recovery": ("fixed", "fixed", "ok"), "Closed": ("null", "source", "null", "source"),
    "Targets": ("denied", "closed", "denied", "closed"), "Invalid": ("zero", "negative"),
    "Mixed": ("grow", "ok", "sink", "sink", "ok", "ok"), "Null": (),
}
FAIL = {"fixed", "null", "source", "denied", "closed", "zero", "negative"}


METHODS = {
    **WRITE_METHODS,
    "06009152": NULL_STREAM + "get_CanWrite",
    "06009165": NULL_STREAM + "Write",
    "06000676": "System.Math::Min",
    "060006EB": "System.Object::GetType",
    "06000A81": "System.Type::GetTypeFromHandle",
    "06000B35": "System.Type::op_Equality",
    "06000B36": "System.Type::op_Inequality",
    "06000C99": "System.ArgumentNullException::ThrowIfNull",
    "06000C9D": "System.ArgumentNullException::Throw",
    "06000CA2": "System.ArgumentOutOfRangeException::.ctor",
    "06000CA9": "System.ArgumentOutOfRangeException::ThrowNegativeOrZero",
    "06000CB2": "System.ArgumentOutOfRangeException::ThrowIfNegativeOrZero",
    "060016BB": "System.Int32::IsNegative",
    "060016C3": "System.Int32::System.Numerics.INumberBase<System.Int32>.IsZero",
    "06001F58": "System.SR::Format",
    "0600217B": "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegativeNonZero",
    "060084FF": "System.Reflection.MemberInfo::get_Name",
    "06009114": "System.IO.Stream::GetCopyBufferSize",
    "06009143": "System.IO.Stream::ValidateCopyToArguments",
    "0600942A": "System.IO.MemoryStream::get_CanRead",
    "0600942B": "System.IO.MemoryStream::get_CanSeek",
    "06009438": "System.IO.MemoryStream::InternalEmulateRead",
    "0600943C": "System.IO.MemoryStream::get_Position",
    "06009443": "System.IO.MemoryStream::CopyTo",
}


def reference(out, caller):
    if caller is None:
        (out / "global.json").write_text(
            '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        (out / "NuGet.Config").write_text(
            "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
        project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
                   "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
        code = Path(__file__).with_name("MemoryStreamTransfer.cs.in").read_text(encoding="utf-8")
        caller = build(out / "caller", "MemoryStreamTransfer", code, project)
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
    require(expected["Recovery"] == tuple(32032 + ((x & 255) * 100000) for x in INPUTS)
            and expected["Closed"] == tuple(30473042 ^ x for x in INPUTS)
            and expected["Targets"] == tuple(30326032 ^ x for x in INPUTS)
            and expected["Invalid"] == (107105, 107105, 107105, 125105, 107105), "exception oracle drift")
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
            require((owner, target, sig) in DECLARATIONS, row)
            sites[name].append((method, pc, operand, DECLARATIONS[owner, target, sig]))
        elif kind == "slot":
            slots.add(tuple(parts))
        else:
            raise ValueError(row)
    require(slots == SLOTS and set(bodies) == set(BODIES), "slot or method drift")
    require(tuple(sites) == tuple(PATHS) and all(len(sites[n]) == {"Mixed": 2, "Null": 3}.get(n, len(p))
                                                  for n, p in PATHS.items()), "caller sites changed")
    return caller, expected, sites, bodies


def check_events(frame, path):
    """Validate each child frame in order, with both the original operand and its effective target."""
    def child(pc, token, *nested, raw=None, event="return"):
        return (pc, raw or token, token, event, nested)

    def service(pc, token):
        return child(pc, token, event="service")

    def throwing(pc, token):
        return child(pc, token, raw="00000000", event="throw")

    def resource(pc, token):
        return child(pc, token, service("0005", "06001F56"))

    def closed(pc):
        return child(pc, "06002486", resource("0001", "060022DE"), service("0006", "06001BF1"),
                     throwing("000B", "06002486"), event="unwind")

    def null_guard():
        if path != "null":
            return child("0006", "06000C99")
        cause = child("0004", "06000C9D", service("0001", "06000C95"), throwing("0006", "06000C9D"),
                      event="unwind")
        return child("0006", "06000C99", cause, event="unwind")

    def validation():
        yield null_guard()
        if path == "null":
            return
        guard = [child("0001", "060016BB", raw="0A00024B")]
        if path != "negative":
            guard.append(child("000F", "060016C3", raw="0A00024A"))
        if path in ("negative", "zero"):
            guard.append(child("001E", "06000CA9", resource("0007", "0600217B"),
                               service("0013", "06001F58"), service("0018", "06000CA2"),
                               throwing("001D", "06000CA9"), raw="2B000215", event="unwind"))
            yield child("0011", "06000CB2", *guard, raw="2B000850", event="unwind")
            return
        yield child("0011", "06000CB2", *guard, raw="2B000850")
        yield child("0017", "06009152" if path == "sink" else "0600942C", raw="06009104")
        if path in ("closed", "denied"):
            yield child("001F", "0600942A", raw="06009103")
            if path == "closed":
                yield service("002C", "060006EB")
                yield service("0031", "060084FF")
                yield closed("0036")
            else:
                yield child("0026", "06002483", resource("0000", "060022D4"), service("0005", "06001ACE"),
                            throwing("000A", "06002483"), event="unwind")

    def transfer(copy):
        if copy:
            yield service("0001", "060006EB")
            yield service("000B", "06000A81")
            yield child("0010", "06000B36", child("0002", "06000B35"))
            failed = path in ("null", "closed", "denied", "negative", "zero")
            yield child("0022", "06009143", *validation(), event="unwind" if failed else "return")
            if failed:
                return
        else:
            yield null_guard()
            if path == "null":
                return
        pc = "0028" if copy else "000C"
        if path == "source":
            yield child(pc, "0600942D", closed("0009"), event="unwind")
            return
        yield child(pc, "0600942D")
        if copy:
            yield child("003D", "06009438", child("0001", "0600942D"))
            if path == "eof":
                return
        yield child("0050" if copy else "002B", "06009165" if path == "sink" else "06009449", raw="0600913C",
                    event="unwind" if path in FAIL else "return")

    def verify(parent, expected):
        for item, (pc, raw, token, event, nested) in zip(parent.children, expected, strict=True):
            require(item.row == (parent.row[0], CORE, parent.row[6], "IL_" + pc, raw,
                                 CORE, token, METHODS[token]), item.row)
            if isinstance(item, LinkedFrame):
                require(item.outcome == event, item.row)
                if token == "06009449":
                    check_write(item, path)
                else:
                    verify(item, nested)
            else:
                require(item.event == event and not nested, item.row)

    require(frame.outcome == ("unwind" if path in FAIL else "return"), frame.row)
    if frame.row[6] == "0600910E":
        size = [child("0007", "0600942B", raw="06009105"),
                child("000F", "0600943B", child("0001", "0600942D"), raw="06009107"),
                child("0016", "0600943C", child("0001", "0600942D"), raw="06009108")]
        if path != "eof":
            size.append(child("0030", "06000676"))
        verify(frame, (child("0003", "06009114", *size),
                       child("0008", "06009443", *transfer(True), raw="0600910F")))
    else:
        verify(frame, transfer(frame.row[6] == "06009443"))


def verify_slots(frames):
    for caller, pc, slot, target, name in SLOTS:
        rows = next([list(e.row) + [e.event] for e in f.events()] for f in frames
                    if f.row[7] in TARGETS and any(e.row[2:5] == (caller, pc, slot) for e in f.events()))
        require(list(parse_events(rows, virtual_calls=VIRTUAL_CALLS)), "incomplete virtual evidence")
        for column, value in ((3, "IL_00FF"), (4, "06009134"), (6, "06009447")):
            changed = [row.copy() for row in rows]
            for row in changed:
                if row[2:5] == [caller, pc, slot]:
                    require(row[6:8] == [target, STREAM + name], "wrong override")
                    row[column] = value
            try:
                list(parse_events(changed, virtual_calls=VIRTUAL_CALLS))
            except ValueError:
                continue
            raise ValueError("ambiguous virtual evidence")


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
        order = {"Mixed": "mmnm", "Null": ""}.get(name, "m")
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
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=VIRTUAL_CALLS)

    def check_legacy(result):
        values, _, frames = result
        require(not any(f.row[7] in TARGETS for f in frames), "unexpected legacy setter")
        failed = {"Closed": 32213201, "Targets": 32343234}
        for name, vs in expected.items():
            for x, v in zip(INPUTS, vs, strict=True):
                legacy = failed[name] ^ x if name in failed else v
                if name == "Recovery":
                    legacy = 34034 + (x & 255) * 100000
                if name == "Invalid":
                    legacy = 0
                require(values[name, x] == (legacy, 0), f"legacy drift {name} {x}")

    if baseline is not None:
        check_legacy(run("baseline", images, executables=baseline))
    result = run("normal", images)
    count, unwound = check_run(result, expected, sites, inputs[caller])
    verify_slots(result[2])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    refused(run("missing", images[:1]), "missing implementation")
    refused(run("duplicate", images + images[1:]), "ambiguous implementation")
    check_legacy(run("no-facade", images[1:]))

    # Only temporary test images read by NovaCLR. The reference process has exited.
    core = images[1].read_bytes()
    for label, target, old, new, case in (
        ("write-slot", "MemoryStream.WriteTo", "6F3C910006", "6F35910006", "Whole"),
        ("write-buffer", "MemoryStream.WriteTo", "7B4D1E0004", "7B511E0004", "Whole"),
        ("copy-slot", "MemoryStream.CopyTo", "6F3C910006", "6F35910006", "Tail"),
        ("copy-type", "MemoryStream.CopyTo", "D000090002", "D0CA080002", "Tail"),
        ("copy-helper", "MemoryStream.CopyTo", "2838940006", "282D940006", "Tail"),
        ("read-field", "MemoryStream.InternalEmulateRead", "7D4F1E0004", "7D501E0004", "Tail"),
        ("default-slot", "Stream.CopyTo", "6F0F910006", "6F35910006", "DefaultSize"),
        ("size-slot", "Stream.GetCopyBufferSize", "6F05910006", "6F03910006", "DefaultSize"),
        ("validate-slot", "Stream.ValidateCopyToArguments", "6F04910006", "6F05910006", "Tail"),
        ("type-test", "Type.op_Equality", "0275B5000002", "0275CB000002", "Tail"),
    ):
        body = bodies[target]
        before, after = bytes.fromhex(old), bytes.fromhex(new)
        require(core.count(body) == 1 and body.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refused(run(label, [images[0], path], (case,)), label, 3 if label == "copy-helper" else 5)
    require(result == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {count} linked transfers ({unwound} unwinds) per order, "
          "two receivers, default and explicit buffer sizes, aliasing, closed streams, faults and recovery")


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
