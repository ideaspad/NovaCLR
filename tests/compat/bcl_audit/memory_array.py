"""TASK-044. MemoryStream.ToArray and its closed byte-array graph on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/memory_array.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE to replace MemoryStreamArray.cs.in or --caller DLL to reuse an optimized C# 14 build.
Pass --baseline-hosts FROZEN to compare with hosts predating the ToArray migration.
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

TARGET = STREAM + "ToArray"
TOKEN = "06009448"
PATHS = {"Backing": "ee", "Empty": "ee", "Window": "cc", "Growth": "ccc",
         "Boundary": "c", "Recover": "cc", "Null": "n"}
TYPE_SLOT = ("06000ACC", "IL_0001", "06000ACD", "06000880", "System.RuntimeType::IsValueTypeImpl")
HANDLE_SLOT = ("06000615", "IL_0017", "06000B0D", "060008C0", "System.RuntimeType::get_TypeHandle")
SNAPSHOT_CALLS = VIRTUAL_CALLS | {(CORE, *slot[:3], CORE, *slot[3:]) for slot in (TYPE_SLOT, HANDLE_SLOT)}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *metadata = proc.stderr.decode("utf-8").splitlines()
    module, mvid, token, sig, body = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003"
            and token == TOKEN and sig == "20001D05", "unexpected CoreLib or method")
    sites = defaultdict(list)
    for row in metadata:
        name, owner, pc, operand = row.split("\t")
        sites[name].append((owner, pc, operand))
    rows = [row.split("\t") for row in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(PATHS) and all(r[0] == "Entry" and len(r) == 7 for r in rows)
            and list(sites) == list(PATHS) and all(len(sites[n]) == len(p) for n, p in PATHS.items()),
            "incomplete oracle or call sites")
    expected = {n: tuple(map(int, values)) for _, n, *values in rows}
    require(expected["Backing"] == tuple(x ^ 31 for x in INPUTS)
            and expected["Empty"] == tuple(x ^ 49 for x in INPUTS)
            and all(v >= 0 for n in ("Growth", "Window", "Boundary", "Recover") for v in expected[n]),
            "reference array identity, window or state changed")
    return expected, sites, bytes.fromhex(body)


def check_snapshot(frame, empty=False, worker=False, movement=None):
    require(frame.outcome == "return" and frame.row[6:] == (TOKEN, TARGET), "wrong snapshot target or exit")
    roots = [(f.row[3], f.row[4], f.row[6], f.row[7]) for f in frame.children]
    rows = list(frame.events())
    require(all(e.row[1] == e.row[5] == CORE for e in rows[1:-1]), "foreign snapshot dependency")
    if empty:
        require(roots == [("IL_0011", "2B00025B", "060002BC", "System.Array::Empty")], "wrong empty path")
        require(all(e.row[6] in (TOKEN, "060002BC", "060002F9") and e.event in ("enter", "return")
                    for e in rows), "unexpected empty array dependency")
        return
    require(roots == [
        ("IL_0019", "2B00025C", "06000606", "System.GC::AllocateUninitializedArray"),
        ("IL_002C", "2B00083D", "060019D7", "System.MemoryExtensions::AsSpan"),
        ("IL_0035", "0A0001A9", "06001E7F", "System.Span`1::op_Implicit"),
        ("IL_003A", "0A00154D", "06001E86", "System.Span`1::CopyTo"),
    ], "wrong nonempty snapshot path")
    calls = [e.row[6] for e in rows if e.event == "enter"]
    allocation = ["06000615", "06000A81", "060008C0", "06000706", "060006FD",
                  "06000705", "060083B6", "060083B5"] if worker else []
    primitive = ["06000A81", "06000ACC", "06000880", "0600084D", "0600816B",
                 "0600816D", "0600816E", "0600814C", "060005E0"]
    tail = [movement] if movement else []
    require(calls == [TOKEN, "06000606", *allocation, "060019D7", "06001E75", *primitive,
                      "06001E7F", "06001E74", *primitive, "06001E86", "06001E7A", "0600036B", "06001EAB", *tail],
            "missing allocation, span construction, type checks or managed copy")
    services = [(e.row[2], e.row[3], e.row[4], e.row[6]) for e in rows if e.event == "service"]
    calls = [("06000606", "IL_0003", "2B000092", "06008134")]
    if worker:
        calls.extend([("060083B6", "IL_0001", "2B00117D", "0600835F"),
                      ("06000615", "IL_002A", "060005CB", "060005CB")])
    calls.extend([("06001E75", "IL_0055", "2B00032C", "06007BA9"),
                  ("06001E75", "IL_005C", "2B0004B3", "06008364"),
                  ("06001E74", "IL_003A", "2B00032C", "06007BA9"),
                  ("0600036B", "IL_0000", "2B000092", "06008134"),
                  ("0600036B", "IL_0008", "2B000055", "06008362"),
                  ("0600036B", "IL_000E", "2B000055", "06008362")])
    require(services == calls, "unexpected snapshot service")
    for slot, count in ((TYPE_SLOT, 2), (HANDLE_SLOT, int(worker))):
        edge = CORE, *slot[:3], CORE, *slot[3:]
        require(sum(e.event == "enter" and e.row[1:] == edge for e in rows) == count, "wrong virtual slot")


def check_run(result, expected, sites, caller_hash, legacy=False):
    values, trace, frames = result
    if legacy:
        expected = {**expected, "Backing": tuple(x ^ 9 for x in INPUTS), "Empty": (-1,) * len(INPUTS)}
    require(all(values[n, x] == (v, 0) for n, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result, alias or side effect changed")
    calls = defaultdict(list)
    for name, pc, opcode, token, entry, owner in trace:
        if opcode == "6F" or int(opcode, 16) >= 0x10000:
            calls[entry, owner, pc].append((name, opcode, token))
    actual = iter(f for f in frames if f.row[7] == TARGET)
    counts = Counter()
    for name, paths in PATHS.items():
        entry = "Entry::" + name
        for index, (owner, pc, operand) in enumerate(sites[name]):
            seq = [(entry, "6F", operand)]
            if name != "Null":
                seq.append((entry, "100E2", "00000014") if legacy else (TARGET, "20000", TOKEN))
            if legacy and name == "Empty" and index:
                seq = []
            require(calls[entry, owner, pc] == seq * len(INPUTS), f"unexpected dispatch {entry} {pc}")
        if legacy:
            continue
        for x in INPUTS:
            for (owner, pc, operand), path in zip(sites[name], paths, strict=True):
                if path == "n":
                    continue
                frame = next(actual)
                require(frame.row == (entry, caller_hash, owner, pc, operand, CORE, TOKEN, TARGET), frame.row)
                worker = name == "Boundary" and x not in (0, 1)
                tail = None
                if name == "Boundary" and x != 0:
                    tail = "0600838C" if x in (1, -1) else "06000369"
                check_snapshot(frame, path == "e", worker, tail)
                counts[path] += 1
                counts["worker"] += worker
                counts["cctor"] += sum(e.event == "enter" and e.row[6] == "060002F9" for e in frame.events())
    require(next(actual, None) is None, "unexpected ToArray frame")
    if not legacy:
        require(counts == Counter(e=20, c=40, worker=3, cctor=1), f"wrong snapshot counts {counts}")


def verify(hosts, runtime, out, caller, baseline, source=None):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "MemoryStreamArray", source)
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, body = reference(out, caller)

    def run(label, fx, methods=PATHS, executables=hosts):
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=SNAPSHOT_CALLS)

    if baseline:
        check_run(run("baseline", images, executables=baseline), expected, sites, inputs[caller], True)
    normal = run("normal", images)
    check_run(normal, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])

    def refuse(label, fx):
        values, trace, frames = run(label, fx, ("Window", "Boundary"))
        require(not trace and not frames and all(c == 5 for _, c in values.values()),
                label + " was not rejected before execution")

    refuse("missing", images[:1])
    refuse("duplicate", images + images[1:])
    # The closed span graph also checks the implementation image digest. The
    # mutations exercise rejection and recovery, not a unique rejection cause.
    core = images[1].read_bytes()
    for label, prior, replacement in (("wrong-source", "7B501E0004", "7B4F1E0004"),
                                      ("wrong-array", "285C02002B", "285B02002B"),
                                      ("wrong-span", "28A901000A", "284D15000A")):
        before, after = bytes.fromhex(prior), bytes.fromhex(replacement)
        require(core.count(body) == 1 and body.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(body, body.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            refuse(label, [images[0], path])
    require(normal == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 35 rows, 60 ToArray frames, 20 empty results, 40 copies, 3 GC worker calls per order, "
          "shared identity, explicit zero buffers, disposal, window offsets, invalid images and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "MemoryStreamArray")
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None, args.source.resolve())
