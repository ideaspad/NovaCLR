"""TASK-031. Exercise Memory<T> array views and copies on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/memory_views.py --hosts HOSTS --runtime FX --out NEW
Use --caller DLL or --source MemoryArray.cs to supply the optimized C# 14 fixture.
Pass --reload-host EXE to replay in successive contexts of a single audit process.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from memory_array import SNAPSHOT_CALLS
from migration import require
from stream_fixture import caller_arguments, compile_caller


# Each character denotes a distinct call site. The two exception paths distinguish
# an anonymous parameter (u) from "start" (p). Null callvirt (n) skips the callee.
# A copy either returns a shared empty vector (e) or copies the projected region (c).
PATHS = {
    "Mutable": "......", "ReadOnly": "......", "Bytes": "......", "Chars": "........",
    "Empty": "." * 18, "Invalid": "..upu..", "Bounds": ".ppu.", "Preserved": ".....",
    "EmptyIdentity": "...eeeeeee", "Snapshot": "....c.c", "Units": ".c.c", "Immutable": ".c.",
    "StringFirst": "ecc.en", "ArrayFirst": ".ee", "TextThenMemory": "e.e", "MemoryThenText": ".ee",
    "Closed": "......",
}
STANDALONE = ("TextThenMemory", "MemoryThenText")
MEMORY = "System.Memory`1::"
READ = "System.ReadOnlyMemory`1::"
CHARS = "System.String::ToCharArray"
INIT = "System.Array+EmptyArray`1::.cctor"
EMPTY = "System.Array::Empty"


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *metadata = proc.stderr.decode("utf-8").splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003",
            "unexpected CoreLib implementation")
    sites = defaultdict(list)
    for row in metadata:
        name, owner, pc, op, member, target, method = row.split("\t")
        require(method.startswith((MEMORY, READ)) or method == CHARS, "unexpected view owner")
        sites["Closed" if name == "Window" else name].append((owner, pc, op, member, target, method))
    rows = [row.split("\t") for row in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(PATHS) and all(r[0] == "Entry" and len(r) == 7 for r in rows)
            and list(sites) == list(PATHS) and all(len(sites[n]) == len(p) for n, p in PATHS.items()),
            "incomplete view oracle or call sites")
    expected = {n: tuple(map(int, values)) for _, n, *values in rows}
    scores = {"Mutable": 87, "ReadOnly": 713, "Empty": 317, "Invalid": 7, "Bounds": 107, "Preserved": 421,
              "EmptyIdentity": 43, "Snapshot": 71, "Immutable": 0xdc1a, "StringFirst": 101,
              "ArrayFirst": 159, "TextThenMemory": 631, "MemoryThenText": 817, "Closed": 502 + 10 * 402 + 1000 * 602}
    require(all(expected[n] == tuple(x ^ mask for x in INPUTS) for n, mask in scores.items()),
            "unexpected alias, unwind or identity result")
    require(expected["Bytes"] == tuple(4000000 + ((x + 3) & 255) + 1000 * ((x + 7) & 255) for x in INPUTS)
            and expected["Chars"] == tuple(200000 + (x & 65535) + 1000000 * ((x + 3) & 15) for x in INPUTS)
            and expected["Units"] == tuple((x & 65535) ^ (x & 255) ^ 901 for x in INPUTS),
            "unexpected byte or UTF-16 view")
    return expected, sites


def check_frame(frame, path):
    entered = Counter(e.row[7] for e in frame.events() if e.event == "enter")
    method = frame.row[7]
    if path in "up":
        helper = "06002475" if path == "p" else "0600244A"
        require(frame.outcome == "unwind" and any(e.row[6] == helper and e.event == "unwind"
                for e in frame.events()) and entered["System.ThrowHelper::GetArgumentName"] == int(path == "p"),
                "wrong managed exception path")
        return
    require(frame.outcome == "return", "unexpected unwind")
    if path in "ec":
        is_empty = path == "e"
        require(entered[EMPTY] == int(is_empty) and entered["System.Buffer::Memmove"] == int(not is_empty)
                and entered["System.SpanHelpers::Memmove"] == int(not is_empty), "wrong array allocation path")
        if method != CHARS:
            readonly = method == READ + "ToArray"
            owner = READ if readonly else MEMORY
            child = "System.ReadOnlySpan`1::ToArray" if readonly else "System.Span`1::ToArray"
            require(method == owner + "ToArray" and entered[owner + "get_Span"] == 1 and entered[child] == 1,
                    "missing view or span copy")
    elif method.endswith("::get_Span"):
        child = "System.ReadOnlySpan`1::.ctor" if method.startswith(READ) else "System.Span`1::.ctor"
        require(entered[child] == 1, "missing span construction")


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[n, x] == (v, 0) for n, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "wrong memory result")
    calls = defaultdict(list)
    for name, pc, opcode, token, entry, owner in trace:
        calls[entry, owner, pc].append((name, opcode, token))
    linked = defaultdict(list)
    for frame in frames:
        if frame.row[7].startswith((MEMORY, READ)) or frame.row[7] == CHARS:
            linked[frame.row].append(frame)
    for n, paths in PATHS.items():
        entry = "Entry::" + n
        # One generic body closes the same MemberRefs over three element types.
        caller = "Entry::Window" if n == "Closed" else entry
        repeats = len(INPUTS) * (3 if n == "Closed" else 1)
        for (owner, pc, op, member, target, method), path in zip(sites[n], paths, strict=True):
            dispatch = [(caller, op, member)]
            if path != "n":
                dispatch.append((method, "20001" if path in "up" else "20000", target))
            require(calls[entry, owner, pc] == dispatch * repeats, f"wrong dispatch {entry} {pc}")
            row = (entry, caller_hash, owner, pc, member, CORE, target, method)
            found = linked.pop(row, [])
            require(len(found) == (0 if path == "n" else repeats), f"wrong frame count {entry} {pc}")
            for frame in found:
                check_frame(frame, path)
    counts = Counter(e.row[7] for f in frames for e in f.events() if e.event == "enter")
    require(not linked and counts[INIT] == 3 and counts[EMPTY] == 100 and counts[CHARS] == 35
            and counts["System.Type::get_IsValueType"] == 70, "closed array or type dispatch changed")


def reload_contexts(host, caller, out, case_names):
    cmd = [host]
    for index, (label, dependencies) in enumerate(case_names):
        if index:
            cmd.append("--next")
        for dependency in dependencies:
            cmd.extend(["--load", dependency])
        cmd.extend([caller, out / (label + ".tsv"), out / (label + ".reload.dispatch.tsv"),
                    out / (label + ".reload.managed.tsv")])
    proc = subprocess.run(cmd, capture_output=True, timeout=300)
    (out / "reload.log").write_bytes(proc.stdout + proc.stderr)
    require(proc.returncode == 0, "context replay failed")
    for label, _ in case_names:
        for kind in ("managed", "dispatch"):
            require((out / f"{label}.{kind}.tsv").read_bytes() ==
                    (out / f"{label}.reload.{kind}.tsv").read_bytes(), "stale state after destroy " + label)


def verify(hosts, runtime, out, caller, baseline, reload_host, source):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "MemoryArray", source)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    if reload_host:
        binaries.append(reload_host)
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites = reference(out, caller)

    def run(label, fx, methods=PATHS, executables=hosts, subject=caller):
        return capture(executables, fx, out, subject, label, methods, expected, virtual_calls=SNAPSHOT_CALLS)

    def refuse(label, fx, methods=("Mutable", "TextThenMemory"), subject=caller):
        values, trace, frames = run(label, fx, methods, subject=subject)
        require(not trace and not frames and all(code == 5 for _, code in values.values()),
                label + " should fail before execution")

    if baseline:
        old, _, _ = run("baseline", images, executables=baseline)
        require(all(code == (5 if n == "Closed" else 0) for (n, _), (_, code) in old.items()),
                "unexpected baseline status")
        differences = {(n, x): v for (n, x), (v, code) in old.items()
                       if not code and v != expected[n][INPUTS.index(x)]}
        require(differences == {
            (n, x): v for x in INPUTS for n, v in (("Invalid", x ^ 5), ("Bounds", x ^ 104),
                ("EmptyIdentity", -1), ("StringFirst", -2), ("ArrayFirst", -1))}, "unexpected baseline")
    normal = run("normal", images)
    check_run(normal, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    for method in ("StringFirst", "ArrayFirst"):
        values, _, frames = run(method, images, (method,))
        require(all(values[method, x] == (v, 0) for x, v in zip(INPUTS, expected[method], strict=True))
                and sum(e.row[7] == INIT and e.event == "enter" for f in frames for e in f.events()) == 1,
                "wrong first closed initialization " + method)
    standalone, _, frames = run("standalone", [], STANDALONE)
    require(not frames and all(standalone[n, x] == (v, 0) for n in STANDALONE
            for x, v in zip(INPUTS, expected[n], strict=True)), "standalone empty identity changed")
    refuse("missing", images[:1])
    refuse("duplicate", images + images[1:])
    with tempfile.TemporaryDirectory(dir=out) as work:
        code = caller.read_bytes()
        # Move !0 to !1 in the three-argument ctor, keeping the method arity.
        signature = bytes.fromhex("2003011D13000808")
        require(code.count(signature) == 1, "ambiguous caller signature")
        changed = Path(work) / caller.name
        changed.write_bytes(code.replace(signature, bytes.fromhex("2003011D13010808")))
        (out / "variable.sha256").write_text(digest(changed) + "\n", encoding="ascii")
        refuse("variable", images, ("Mutable", "ReadOnly"), changed)
        core = images[1].read_bytes()
        code = bytes.fromhex("02286007000A0A1200286807000A2A")
        require(core.count(code) == 1, "ambiguous copy implementation")
        other = Path(work) / images[1].name
        other.write_bytes(core.replace(code, code[:-1] + b"\x00"))
        (out / "changed.sha256").write_text(digest(other) + "\n", encoding="ascii")
        refuse("changed", [images[0], other])
    require(normal == run("restored", images), "restored execution changed")
    if reload_host:
        reload_contexts(reload_host, caller, out, [
            ("StringFirst", images), ("standalone", []), ("ArrayFirst", images),
            ("reverse", images[::-1]), ("normal", images)])
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 85 rows, 585 view and string roots, 30 unwinds, 3 closed array initializers, "
          "empty aliases, copy independence, standalone, missing and altered framework, recovery"
          + (", 5 successive contexts" if reload_host else ""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "MemoryArray")
    parser.add_argument("--baseline-hosts", type=Path)
    parser.add_argument("--reload-host", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None,
           args.reload_host.resolve() if args.reload_host else None, args.source.resolve())
