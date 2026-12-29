"""Compare .NET 10.0.14 List<Int32> capacity calls and two priority hosts.

Use --hosts DIR --runtime FX --out NEW. Optional --check EXE or --build DIR
adds an internal storage comparison. --previous DIR checks the earlier
native registrations. --ablated DIR verifies that removing both registrations
does not change execution and that the unbound form fails before execution.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import LIST, check_copy3, reference
from list_trim_linked import check_root, dotnet, native_client
from migration import require


HERE = Path(__file__).resolve().parent
# e retains, j grows an empty list, g grows an occupied list. s assigns
# without a copy, b assigns and copies. q and v are range exceptions.
PATHS = {
    "Reserve": ("eP", "jP", "jP", "eP", "jP"),
    "Existing": "AeNI",
    "Grow": "AAgPII",
    "Shrink": "AAAbsPNI",
    "Resize": "sAbPI",
    "Release": "ACsPEPI",
    "Large": "A" * 129 + "gbP" + "I" * 129,
    "WrongMinimum": "AqLPN",
    "BelowCount": "AAvLPN",
    "Missing": "",
    "EnsureFault": "q",
    "SetFault": "v",
    "EnsureShort": "A",
    "SetShort": "A",
    "Exact": "AgbbNI",
    "Recover": "AbgI",
}
FAULTS = {"EnsureFault": "0600000B IL_000C", "SetFault": "0600000C IL_000C"}
QUOTA = {"EnsureShort": "0600000D IL_0019", "SetShort": "0600000E IL_001A"}
ENSURE = "0600A460"
SETTER = "0600A444"
THROW = "06002476"


def check_range(events, reserve):
    root, site, getter, branch = (ENSURE, "0008", "06002163", "0199") if reserve else (
        SETTER, "000C", "0600216E", "019F")
    factory = "060024B3"
    name = "060024BD"
    resource = "060024BE"
    expected = [
        (root, site, THROW, "enter"),
        (THROW, "0002", factory, "enter"),
        (factory, "0001", name, "enter"),
        (factory, "0001", name, "return"),
        (factory, "0007", resource, "enter"),
        (resource, branch, getter, "enter"),
        (getter, "0005", "06001F56", "service"),
        (resource, branch, getter, "return"),
        (factory, "0007", resource, "return"),
        (factory, "000C", "06000CA0", "service"),
        (THROW, "0002", factory, "return"),
        (THROW, "0007", THROW, "throw"),
        (root, site, THROW, "unwind"),
    ]
    require([(e.row[2], e.row[3][3:], e.row[6], e.event) for e in events] == expected,
            "wrong capacity exception dependencies")


def capacity(frame, caller, entry, code):
    reserve = code in "ejgq"
    token = ENSURE if reserve else SETTER
    name = "EnsureCapacity" if reserve else "set_Capacity"
    require(frame.row[0] == "Entry::" + entry and frame.row[1] == caller and frame.row[4].startswith("0A") and
            frame.row[5:] == (CORE, token, LIST + name), f"{entry} {code} wrong binding")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "wrong nested image")
    if code in "qv":
        require(frame.outcome == "unwind", "missing capacity exception")
        check_range(events, reserve)
        return
    require(frame.outcome == "return", f"wrong {name} outcome")
    if code in "gb":
        events = check_copy3(events, 4 if reserve else 0)
    expected = []
    if code in "jg":
        grow = (ENSURE, "IL_001A", "0A00204F", "0600A461", LIST + "Grow")
        get = ("0600A461", "IL_0003", "0A002057", "0600A463", LIST + "GetNewCapacity")
        assign = ("0600A461", "IL_0008", "0A002058", SETTER, LIST + "set_Capacity")
        expected = [(*grow, "enter"), (*get, "enter"), (*get, "return"),
                    (*assign, "enter"), (*assign, "return"), (*grow, "return")]
    require([(*e.row[2:5], *e.row[6:], e.event) for e in events] == expected,
            f"wrong {entry} {code} capacity path")


def replay(hosts, fx, out, caller, rows, group):
    values, trace, frames = capture(hosts, fx, out, caller, group, tuple(rows), rows)
    previous = group == "previous"
    log = (out / (group + ".priority_plain.log")).read_text(encoding="utf-8")
    for name, expected in rows.items():
        if not previous and (name in FAULTS or name in QUOTA):
            if name in FAULTS:
                reason, site = "System.ArgumentOutOfRangeException", FAULTS[name]
                origin = ("0x06002476 IL_0007 [System.Private.CoreLib.dll!"
                          "System.ThrowHelper.ThrowArgumentOutOfRangeException]")
            else:
                reason, site = "list storage limit", QUOTA[name]
                origin = ("0x0600A444 IL_0021 [System.Private.CoreLib.dll!"
                          "System.Collections.Generic.List`1.set_Capacity]")
            message = f"invoke: 0x{site}: {reason} [ListCapacityCalls.dll!Entry.{name}] origin={origin}"
            require(log.count(message) == len(INPUTS), f"{group} missing physical {name} failure")
        for x, answer in zip(INPUTS, expected, strict=True):
            status = 6 if name in FAULTS else 7 if name in QUOTA else 0
            if previous and name in ("WrongMinimum", "BelowCount"):
                answer = -2
            sentinel = 2147483647 if answer == -2147483648 else -2147483648
            want = (sentinel if status else answer, status)
            require(values[name, x] == want, f"{group} {name} {x} {values[name, x]} != {want}")
    native = Counter(r[3] for r in trace if r[2] == "100B8" and r[3] in {"00000006", "00000007"})
    if previous:
        require(native == Counter({"00000006": 60, "00000007": 45}), "unexpected previous registrations")
        require(not any(f.row[6] in (ENSURE, SETTER) for f in frames), "previous pair already migrated")
        print("PASS previous native assignments=60 reservations=45 observed parameter failures=10", flush=True)
        return dict(native)
    require(not native, f"{group} native capacity calls {native}")
    expected = [(entry, code) for entry, path in PATHS.items() for i in range(len(INPUTS))
                for code in (path if isinstance(path, str) else path[i])]
    require(len(expected) == len(frames), f"{group} roots {len(frames)} vs {len(expected)}")
    observed = Counter()
    caller_hash = digest(caller)
    for frame, (entry, code) in zip(frames, expected, strict=True):
        if code == "L":
            require(frame.row[0] == "Entry::" + entry and frame.row[1] == caller_hash and
                    frame.row[4].startswith("0A") and frame.row[5:] == (CORE, "060009E2", "System.String::get_Length")
                    and not frame.children and frame.outcome == "return", "wrong exception message reader")
        elif code in "ejgsbqv":
            capacity(frame, caller_hash, entry, code)
            observed[code] += 1
        else:
            check_root(frame, caller_hash, entry, code)
    calls = Counter((r[2], r[3]) for r in trace if r[2] in ("20000", "20001") and r[3] in (ENSURE, SETTER))
    require(calls == Counter({("20000", ENSURE): sum(observed[c] for c in "ejg"),
                              ("20000", SETTER): sum(observed[c] for c in "sb"),
                              ("20001", ENSURE): observed["q"], ("20001", SETTER): observed["v"]}),
            f"{group} unexpected capacity dispatch {calls}")
    print(f"PASS {group} successful=60 throws=10 quota=10 frames={len(frames)} sites={dict(observed)}", flush=True)
    return dict(observed)


def null_calls(hosts, fx, out, caller, alternate):
    # Replace two authenticated callvirt opcodes in a copy of the test caller.
    body, first, second = dotnet(caller, "sites", out).read_text(encoding="ascii").splitlines()
    il = bytes.fromhex(body)
    data = bytearray(caller.read_bytes())
    require(data.count(il) == 1 and int(first) < int(second), "ambiguous direct calls")
    start = data.index(il)
    for offset in (int(first), int(second)):
        require(il[offset] == 0x6f, "expected callvirt")
        data[start + offset] = 0x28
    target = out / "direct" / caller.name
    target.parent.mkdir()
    target.write_bytes(data)
    conf = ".runtimeconfig.json"
    target.with_suffix(conf).write_bytes(caller.with_suffix(conf).read_bytes())
    expected = [int(v) for v in dotnet(target, "direct", out).read_text(encoding="ascii").split()]
    require(expected == [113, 113, 127, 127, 113], "unexpected CLR nonvirtual null behavior")
    source = digest(target)
    for group, pair in (("direct-calls", hosts), ("direct-ablated", alternate)):
        if pair is None:
            continue
        rows = {"Missing": expected}
        values, trace, frames = capture(pair.resolve(), fx, out, target, group, ("Missing",), rows)
        require(not any(t[2] == "100B8" for t in trace), "native null replay")
        require(len(frames) == 2 * len(INPUTS), "missing direct frames")
        for i, x in enumerate(INPUTS):
            require(values["Missing", x] == (expected[i], 0), "null receiver exception order")
            for j, (token, field) in enumerate(((SETTER, "IL_0002"), (ENSURE, "IL_000E"))):
                f = frames[2 * i + j]
                require(f.row[0] == "Entry::Missing" and f.row[1] == source and f.row[5:7] == (CORE, token)
                        and f.outcome == "unwind", "wrong null receiver binding")
                if j and x < 0:
                    capacity(f, source, "Missing", "q")
                else:
                    events = list(f.events())[1:-1]
                    require(len(events) == 1 and events[0].event == "throw" and
                            events[0].row[1:7] == (CORE, token, field, "00000000", CORE, token),
                            "expected first field read to throw")
        print(f"PASS {group} null receivers=10 range-before-null=2", flush=True)
    return source


def stable_calls(out, group):
    # The destination of the 516-byte copy in Large can have four alignments
    # modulo 64 on x64. Validate its final managed block independently of the
    # address. Keep all original TSVs and compare every other event verbatim.
    add = ("06008363", "2B000038", "Add")
    read = ("06008379", "2B0004E7", "ReadUnaligned")
    write = ("0600837B", "2B0004E8", "WriteUnaligned")

    def block(sites, types):
        return tuple((site, *kind) for site, kind in zip(sites.split(), types, strict=True))

    first = block("003B 0040", (read, write))
    pair = (add, add, read, write)
    one = block("004E 0056 005B 0060", pair)
    two = block("006E 0076 007B 0080", pair)
    end = block("0088 0090 0095 009A", pair)
    variants = (block("01A9 01B1 01B6 01BB", pair), first + end, first + one + end, first + one + two + end)
    sites = {item[0] for variant in variants for item in variant}
    stable, tail, observed = [], [], Counter()
    for line in (out / (group + ".managed.tsv")).read_text(encoding="utf-8").splitlines():
        entry, source, caller, site, operand, target, token, name, event = line.split("\t")
        large = entry == "Entry::Large"
        if large and caller == "06001EAB" and site[3:] in sites:
            require(source == target == CORE and event == "service" and
                    name.startswith("System.Runtime.CompilerServices.Unsafe::"), "unexpected copy tail")
            tail.append((site[3:], token, operand, name.split("::")[1]))
            continue
        if large and token == "06001EAB" and event == "return":
            require(tuple(tail) in variants, f"unexpected aligned move tail {tail}")
            observed[variants.index(tuple(tail))] += 1
            tail.clear()
        require(not tail, "interrupted copy tail")
        stable.append(line)
    require(sum(observed.values()) == 2 * len(INPUTS) and not tail, "missing large copies")
    print(f"PASS {group} 516-byte copy tails={dict(observed)}", flush=True)
    return stable


def verify(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [args.runtime.resolve() / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    sdk = subprocess.check_output(["dotnet", "--version"], text=True, cwd=out, timeout=60).strip()
    require(sdk == "10.0.403", "wrong SDK")
    source = (HERE / "ListCapacityCalls.cs").read_text(encoding="utf-8")
    caller, rows = reference(out, "ListCapacityCalls", source, tuple(PATHS))
    require(rows["Missing"] == [113] * 5 and all(min(rows[name]) > 0 for name in ("WrongMinimum", "BelowCount")),
            "unexpected Microsoft exception behavior")
    summary = {"sdk": sdk, "images": images, "caller_sha256": digest(caller), "groups": {}}
    for group, hosts, loads in (("previous", args.previous, fx), ("forward", args.hosts, fx),
                                ("reverse", args.hosts, fx[::-1]), ("ablated", args.ablated, fx)):
        if hosts:
            counts = replay(hosts.resolve(), loads, out, caller, rows, group)
            summary["groups"][group] = {"roots": counts, "executables": {
                name: digest(hosts / name) for name in ("priority_plain.exe", "bcl_audit_host.exe")}}
    if args.ablated:
        require(stable_calls(out, "forward") == stable_calls(out, "reverse") == stable_calls(out, "ablated"),
                "managed paths changed beyond checked alignment tails")
        for suffix in (".dispatch.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
            require(digest(out / ("forward" + suffix)) == digest(out / ("ablated" + suffix)),
                    "removing native capacity entries changed " + suffix)
        for image in ("System.Runtime.dll", "System.Private.CoreLib.dll", "System.Collections.dll"):
            reduced = [f for f in fx if f.name != image]
            values, trace, frames = capture(args.ablated.resolve(), reduced, out, caller,
                                           "without-" + image, ("Missing",), rows)
            require(not trace and not frames and all(value == (-2147483648, 5) for value in values.values()),
                    "unbound capacity should refuse before execution")
    summary["direct_sha256"] = null_calls(args.hosts, fx, out, caller, args.ablated)
    if args.build:
        require(not args.check, "choose --build or --check")
        args.check = native_client(args.build.resolve(), out, "list_capacity_binding")
    if args.check:
        layout = dotnet(caller, "layout", out)
        require(len(layout.read_bytes().splitlines()) == 701, "missing array states")
        core = next(p for p in fx if p.name == "System.Private.CoreLib.dll")
        result = subprocess.run([args.check.resolve(), layout, core], capture_output=True, timeout=240)
        (out / "binding.log").write_bytes(result.stdout + result.stderr)
        result.check_returncode()
        print(result.stdout.decode().strip(), flush=True)
        summary["binding_sha256"] = digest(args.check)
        summary["storage_observations"] = result.stdout.decode().splitlines()
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "previous", "ablated", "check", "build"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    verify(parser.parse_args())
