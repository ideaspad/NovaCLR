"""TASK-044. Verify MemoryStream.TryGetBuffer and its closed segment constructor.

python -B tests/compat/bcl_audit/memory_segment.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE to replace MemoryStreamSegment.cs.in or --caller DLL to reuse an optimized C# 14 build.
On .NET 10.0.14 x64, --baseline-hosts optionally checks a host pair predating managed TryGetBuffer.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from memory_slots import STREAM, VIRTUAL_CALLS
from migration import require
from stream_fixture import caller_arguments, compile_caller

TARGET = STREAM + "TryGetBuffer"
TOKEN = "06009434"
CTOR = "06000CD4"
SEGMENT = "System.ArraySegment`1::.ctor"
# s = success, d = default written, n = null receiver before method entry
PATHS = {"Hidden": "sdd", "Window": "sss", "Resize": "ss", "Extend": "sss",
         "Fixed": "ss", "Invalid": "sss", "Empty": "sss", "Null": "sn"}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *metadata = proc.stderr.decode("utf-8").splitlines()
    module, mvid, token, sig, body = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003"
            and token == TOKEN and sig == "20010210151183F80105", "unexpected stream implementation")
    sites = defaultdict(list)
    signatures = set()
    for row in metadata:
        name, owner, pc, operand, raw = row.split("\t")
        sites[name].append((owner, pc, operand))
        signatures.add(bytes.fromhex(raw))
    require(len(signatures) == 1, "unexpected segment overloads")
    signature = signatures.pop()
    require(signature.startswith(bytes.fromhex("200102101511")) and signature.endswith(b"\1\5"),
            "expected a byref byte segment")
    rows = [row.split("\t") for row in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(PATHS) and all(r[0] == "Entry" and len(r) == 7 for r in rows)
            and list(sites) == list(PATHS) and all(len(sites[n]) == len(p) for n, p in PATHS.items()),
            "incomplete oracle or call sites")
    expected = {n: tuple(map(int, values)) for _, n, *values in rows}
    require(expected["Hidden"] == tuple(x ^ 617 for x in INPUTS)
            and expected["Empty"] == tuple(x ^ 725 for x in INPUTS)
            and all(v >= 0 for n, values in expected.items() if n not in {"Hidden", "Empty"} for v in values),
            "reference segment identity, position or failure state changed")
    return expected, sites, bytes.fromhex(body), signature


def check_run(result, expected, sites, caller_hash):
    values, trace, frames = result
    require(all(values[n, x] == (v, 0) for n, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "segment result or storage identity changed")
    calls = defaultdict(list)
    for name, pc, opcode, token, entry, owner in trace:
        if opcode == "6F" or int(opcode, 16) >= 0x10000:
            calls[entry, owner, pc].append((name, opcode, token))
    actual = iter(f for f in frames if f.row[7] == TARGET)
    counts = Counter()
    for name, paths in PATHS.items():
        entry = "Entry::" + name
        for (owner, pc, operand), path in zip(sites[name], paths, strict=True):
            seq = [(entry, "6F", operand)]
            if path != "n":
                seq.append((TARGET, "20000", TOKEN))
            require(calls[entry, owner, pc] == seq * len(INPUTS), f"unexpected dispatch {entry} {pc}")
        for _ in INPUTS:
            for (owner, pc, operand), path in zip(sites[name], paths, strict=True):
                counts[path] += 1
                if path == "n":
                    continue
                frame = next(actual)
                root = (entry, caller_hash, owner, pc, operand, CORE, TOKEN, TARGET)
                ctor = (entry, CORE, TOKEN, "IL_002B", "0A00154B", CORE, CTOR, SEGMENT)
                rows = [(root, "enter")]
                if path == "s":
                    rows.extend([(ctor, "enter"), (ctor, "return")])
                rows.append((root, "return"))
                require([(e.row, e.event) for e in frame.events()] == rows,
                        f"wrong segment construction path {entry} {pc}")
    require(next(actual, None) is None and counts == Counter(s=90, d=10, n=5), "unexpected stream frames")
    events = Counter((e.row[7], e.event) for f in frames for e in f.events())
    for method, entered, unwound in (("set_Capacity", 40, 20), ("EnsureCapacity", 20, 5),
                                     ("get_CanRead", 10, 0), ("get_CanSeek", 10, 0), ("get_CanWrite", 55, 0)):
        key = STREAM + method
        require(events[key, "enter"] == entered and events[key, "unwind"] == unwound
                and events[key, "return"] == entered - unwound, "wrong capacity or capability path " + key)


def verify(hosts, runtime, out, caller, baseline, source=None):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "MemoryStreamSegment", source)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, body, sig = reference(out, caller)

    def run(label, fx, methods=PATHS, executables=hosts, subject=caller):
        return capture(executables, fx, out, subject, label, methods, expected, virtual_calls=VIRTUAL_CALLS)

    def refuse(label, fx, subject=caller, methods=("Hidden", "Window"), executables=hosts):
        values, trace, frames = run(label, fx, methods, executables, subject)
        require(not trace and not frames and all(c == 5 for _, c in values.values()),
                label + " was not rejected before execution")

    if baseline:
        refuse("baseline", images, methods=PATHS, executables=baseline)
    normal = run("normal", images)
    check_run(normal, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])
    refuse("missing", images[:1])
    refuse("duplicate", images + images[1:])
    with tempfile.TemporaryDirectory(dir=out) as work:
        # Change only the caller's closed type argument from byte to sbyte.
        data = caller.read_bytes()
        require(data.count(sig) == 1, "ambiguous segment signature")
        other = Path(work) / caller.name
        other.write_bytes(data.replace(sig, sig[:-1] + b"\4"))
        (out / "sbyte.sha256").write_text(digest(other) + "\n", encoding="ascii")
        refuse("sbyte", images, other)

    # Corrupted implementation images also encounter the closed graph's
    # digest gate. These controls test rejection and restoration, not its cause.
    core = images[1].read_bytes()
    for label, prior, replacement in (("wrong-source", "7B501E0004", "7B4F1E0004"),
                                      ("wrong-ctor", "734B15000A", "734D15000A"),
                                      ("wrong-output", "810A06001B", "810B06001B")):
        before, after = bytes.fromhex(prior), bytes.fromhex(replacement)
        require(core.count(body) == 1 and body.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refuse(label, [images[0], path])
    require(normal == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 40 rows, 100 TryGetBuffer frames, 90 segment constructors, 10 default writes, "
          "5 null receivers per order, aliasing, growth, failed capacity, invalid images and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "MemoryStreamSegment")
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None, args.source.resolve())
