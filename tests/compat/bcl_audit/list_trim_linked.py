"""Replay capacity changes, view lifetimes and cached versus fresh List<Int32> buffers.

python -B tests/compat/bcl_audit/list_trim_linked.py --hosts HOSTS --runtime FX --out NEW
Add --build BUILD to compile the private storage and timing clients against BUILD/novaclr.lib
with MSVC x64. Alternatively pass --check EXE or --timing EXE for standalone clients.
Requires SDK 10.0.403, Windows x64 10.0.14 and both priority hosts. Optional historical
pairs are --baseline (native Clear and TrimExcess), --previous (only TrimExcess native)
and --ablated (new pair without the direct List<Int32>.TrimExcess registration).
Zero means all requested checks passed. Raw quota replays deliberately exit 1.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import statistics
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import LIST, check_add, check_copy3, reference
from migration import require


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
# Independently specified observations, including exact growth sites. A is
# spare, E grows empty, G grows with copy. T is a retained, S a copied and Z
# a zero-length TrimExcess. P is Capacity, N Count, C Clear and I get_Item.
FILL = "EAAAGAAAG" + "A" * 7 + "G" + "A" * 15 + "IP"
PATHS = {
    "Empty": "TP",
    "Tiny": "ACTP",
    "Threshold": "A" * 9 + "TP",
    "Fraction": "A" * 6 + "TP",
    "Shrink": "A" * 8 + "STIPNII",
    "Reuse": "EP" + "AP" * 3 + "GPCNP" + "AP" * 8 + "GPII",
    "Release": "ACPZPEPI",
    "Missing": "",
    "Retained": "AC" + "A" * 8 + "IN",
    "NoCredit": "AC",
    "Credit": "ACZEAAAGPNI",
    "Half": "AAAASEPNII",
    "OneShort": "AAAAAS",
    "Fresh": FILL * 16,
    "Refill": "C" + FILL + ("C" + "A" * 32 + "IP") * 15,
    "TrimRefill": "CT" + FILL + ("CZ" + FILL) * 15,
}
QUOTA = {"NoCredit": "0600000A IL_0027", "OneShort": "0600000D IL_0036"}
WORK = ("Fresh", "Refill", "TrimRefill")
ROOTS = {
    "P": ("0600A443", "get_Capacity"),
    "N": ("0600A445", "get_Count"),
    "I": ("0600A44B", "get_Item"),
    "C": ("0600A458", "Clear"),
    "T": ("0600A48A", "TrimExcess"),
}
TRIM = "TSZ"
ADD = {"A": "fast", "E": "empty", "G": "copy"}


def check_root(frame, caller, entry, code, historical=False):
    require(frame.row[0] == "Entry::" + entry and frame.row[1] == caller and
            frame.row[4].startswith("0A") and frame.row[5] == CORE and frame.outcome == "return",
            f"wrong root for {entry} {code}")
    if code in ADD:
        check_add(frame, caller, ADD[code], historical)
        return
    token, name = ROOTS["T" if code in TRIM else code]
    require(frame.row[6:] == (token, LIST + name), f"wrong {entry} {code} method {frame.row[6:]}")
    nested = list(frame.events())[1:-1]
    expected = []
    if code in "SZ":
        setter = ("0600A48A", "IL_0025", "0A002058", "0600A444", LIST + "set_Capacity")
        expected.append((*setter, "enter"))
        if code == "S":
            nested = check_copy3(nested, 1)
        expected.append((*setter, "return"))
    elif code == "C":
        expected.append(("0600A458", "IL_000E", "2B0004B4", "06008134",
                         "System.Runtime.CompilerServices.RuntimeHelpers::IsReferenceOrContainsReferences", "service"))
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in nested), f"wrong {entry} dependency image")
    require([(*e.row[2:5], *e.row[6:], e.event) for e in nested] == expected,
            f"wrong {entry} {code} dependencies")


def check_readers(frames, caller, reader, insert=False, add_range=False, search=False):
    """Account for nested writes before applying the older getter-site checks."""
    from list_write_linked import check_write
    if reader == "count":
        paths = {"Empty": "N", "Changes": "ANGNUNCN", "Alias": "ENN"}
        getter = "N"
    else:
        prefix = "AA" + ("J" if insert else "") + "T" + ("HH" if search else "")
        prefix += ("R" if add_range else "") + "bPP"
        paths = {"Empty": "P", "Changes": "APGPgUPCPZP", "Prefix": prefix}
        getter = "P"
    expected = [(name, code) for name, path in paths.items() for _ in INPUTS for code in path]
    output = []
    for frame, (name, code) in zip(frames, expected, strict=True):
        if code == "J":
            require(frame.row[0] == "Entry::" + name and frame.row[1] == caller and frame.row[4].startswith("0A")
                    and frame.row[5:] == (CORE, "0600A478", LIST + "Insert") and frame.outcome == "return",
                    "bad prefix insert")
            calls = [event for event in frame.events() if event.event == "enter"]
            copies = [event for event in calls if event.row[7] == "System.Array::Copy"]
            require(len(copies) == 1 and copies[0].row[1:7] ==
                    (CORE, "0600A478", "IL_004D", "0600027F", CORE, "0600027F") and
                    sum(e.row[6] == "06001EAB" for e in calls) == 1, "wrong Insert shift")
        elif code == "H":
            from list_search_linked import check_path
            require(check_path(frame, caller, name, "C") == 2, "Contains examined unused capacity")
        elif code == "R":
            require(frame.row[0] == "Entry::" + name and frame.row[1] == caller and frame.row[4].startswith("0A")
                    and frame.row[5:] == (CORE, "0600A453", LIST + "AddRange") and frame.outcome == "return",
                    "wrong Prefix AddRange")
            calls = [event for event in frame.events() if event.event == "enter"]
            require([e.row[6] for e in calls if e.row[2] == "0600A453"] == ["0600A445", "0600A45F"] and
                    [e.row[1:7] for e in calls if e.row[7] == "System.Array::Copy"] ==
                    [(CORE, "0600A45F", "IL_000F", "0600027F", CORE, "0600027F")], "wrong self-append")
        elif code in "gb":
            from list_capacity_calls import capacity
            capacity(frame, caller, name, code)
        elif code in "UT":
            require(frame.row[0] == "Entry::" + name, "unexpected RemoveAt caller")
            check_write(frame, caller, code)
        else:
            check_root(frame, caller, name, code)
        if code == getter:
            output.append(frame)
    return output


def replay(hosts, fx, out, caller, rows, group, old=""):
    values, trace, frames = capture(hosts, fx, out, caller, group, tuple(rows), rows)
    log = (out / (group + ".priority_plain.log")).read_text(encoding="utf-8")
    for name, expected in rows.items():
        if name in QUOTA:
            failure = (f"invoke: 0x{QUOTA[name]}: list storage limit [ListTrim.dll!Entry.{name}] "
                       "origin=0x0600A444 IL_0021 [System.Private.CoreLib.dll!System.Collections.Generic.List`1.set_Capacity]")
            require(log.count(failure) == len(INPUTS), f"{group} wrong physical quota diagnostic")
        for x, answer in zip(INPUTS, expected, strict=True):
            sentinel = 2147483647 if answer == -2147483648 else -2147483648
            want = (sentinel, 7) if name in QUOTA else (answer, 0)
            require(values[name, x] == want, f"{group} {name} {x} {values[name, x]} != {want}")
    native = Counter((r[0], r[3]) for r in trace if r[2] == "100B8" and
                     r[3] in {"00000004", "00000005", "00000008", "00000009", "0000000B", "00000012"})
    expected_native = Counter()
    wanted = []
    for entry, path in PATHS.items():
        for _ in INPUTS:
            for code in path:
                if code in old:
                    expected_native["Entry::" + entry, "00000012" if code == "C" else "00000008"] += 1
                else:
                    wanted.append((entry, code))
    require(native == expected_native, f"{group} native fallback {native}")
    require(len(frames) == len(wanted), f"{group} roots {len(frames)} vs {len(wanted)}")
    caller_digest = digest(caller)
    for frame, (entry, code) in zip(frames, wanted, strict=True):
        check_root(frame, caller_digest, entry, code, bool(old))
    observed = Counter(code for _, code in wanted)
    dispatch = Counter(r[3] for r in trace if r[2] == "20000")
    require(dispatch["0600A48A"] == sum(observed[c] for c in TRIM) and
            dispatch["0600A458"] == observed["C"] and
            dispatch["0600A450"] == sum(observed[c] for c in ADD), "wrong dispatch counts")
    print(f"PASS {group} successful=70 quota=10 roots={len(frames)} events={dict(observed)}", flush=True)
    return dict(observed)


def dotnet(caller, mode, out):
    process = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller, mode],
                             env={**os.environ, "DOTNET_TieredCompilation": "0"},
                             check=True, capture_output=True, timeout=120)
    require(digest(Path(process.stderr.decode().strip())) == CORE, "oracle drift")
    path = out / (mode + ".tsv")
    path.write_bytes(process.stdout)
    return path


def native_client(build, out, name):
    exe = out / (name + ".exe")
    subprocess.run(["cl", "/nologo", "/std:c++17", "/MD", "/O2", "/DNDEBUG", "/EHsc",
                    "/utf-8", "/bigobj", "/W4", "/WX", "/I" + str(ROOT / "src"),
                    "/I" + str(ROOT / "docs/contracts"), HERE / (name + ".cpp"),
                    build / "novaclr.lib", "/Fe:" + str(exe)], cwd=out, check=True, timeout=300)
    return exe


def samples(path, rows, repeats):
    cases = {key: [] for key in WORK}
    for line in path.read_text(encoding="ascii").splitlines():
        name, sample, runs, ticks, frequency, memory, checksum = line.split("\t")
        require(name in cases and int(sample) == len(cases[name]) and int(runs) == repeats, "wrong sample")
        require(int(ticks) > 0 and int(frequency) > 0, "invalid clock")
        check = 0
        for _ in range(repeats):
            check = (check * 31 + rows[name][INPUTS.index(1)]) & 0xffffffff
        require((int(checksum) & 0xffffffff) == check, f"{name} timing checksum")
        require((memory != "-") == (repeats == 256), "unexpected allocation data")
        cases[name].append((1e6 * int(ticks) / (int(frequency) * repeats),
                            None if memory == "-" else int(memory) / repeats))
    require(all(len(block) == 11 for block in cases.values()), "incomplete sample block")
    summary = {}
    for name, block in cases.items():
        durations, allocations = zip(*block, strict=True)
        summary[name] = {"median_us": statistics.median(durations), "min_us": min(durations),
                         "max_us": max(durations),
                         "median_clr_bytes": None if repeats != 256 else statistics.median(allocations)}
    return summary


def verify(args):
    out = args.out.resolve()
    out.mkdir(parents=True)
    runtime = args.runtime.resolve()
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    sdk = subprocess.check_output(["dotnet", "--version"], text=True, cwd=out, timeout=60).strip()
    require(sdk == "10.0.403", "wrong SDK")
    caller, rows = reference(out, "ListTrim", (HERE / "ListTrimOracle.cs").read_text(encoding="utf-8"), tuple(PATHS))
    require(rows["Fresh"] == rows["Refill"] == rows["TrimRefill"] and rows["Missing"] == [73] * 5,
            "unexpected reference")
    summary = {"sdk": sdk, "images": images, "caller_sha256": digest(caller), "groups": {}, "timing": {}}
    for group, hosts, loads, old in (("baseline", args.baseline, fx, TRIM + "C"),
                                     ("previous", args.previous, fx, TRIM),
                                     ("forward", args.hosts, fx, ""),
                                     ("reverse", args.hosts, fx[::-1], ""),
                                     ("ablated", args.ablated, fx, "")):
        if hosts:
            counts = replay(hosts.resolve(), loads, out, caller, rows, group, old)
            summary["groups"][group] = {"roots": counts, "executables": {
                name: digest(hosts / name) for name in ("priority_plain.exe", "bcl_audit_host.exe")}}
    if args.ablated:
        for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
            require(digest(out / ("forward" + suffix)) == digest(out / ("ablated" + suffix)),
                    "native removal changed " + suffix)
        reduced = [f for f in fx if f.name != "System.Private.CoreLib.dll"]
        values, trace, frames = capture(args.ablated.resolve(), reduced, out, caller, "absent", ("Missing",), rows)
        require(not trace and not frames and all(code == 5 for _, code in values.values()),
                "unbound TrimExcess must refuse before execution")
    if args.build:
        require(not args.check and not args.timing, "choose --build or separate executables")
        args.check = native_client(args.build.resolve(), out, "list_trim_binding")
        args.timing = native_client(args.build.resolve(), out, "list_trim_timing")
    if args.check:
        layout = dotnet(caller, "layout", out)
        storage = dotnet(caller, "storage", out)
        require(len(layout.read_bytes().splitlines()) == 236, "missing array states")
        require(len(storage.read_bytes().splitlines()) == 1588, "missing workload slots")
        result = subprocess.run([args.check.resolve(), layout, caller, fx[1], fx[2], fx[0], storage],
                                capture_output=True, timeout=240)
        (out / "binding.log").write_bytes(result.stdout + result.stderr)
        result.check_returncode()
        print(result.stdout.decode().strip(), flush=True)
        summary["binding_sha256"] = digest(args.check)
        summary["storage_observations"] = result.stdout.decode().splitlines()
    if args.timing:
        timings = summary["timing"]
        timings["net10"] = samples(dotnet(caller, "time", out), rows, 256)
        for name, option in (("scalar", []), ("batch16", ["batch"])):
            path = out / (name + ".tsv")
            with path.open("wb") as stream:
                subprocess.run([args.timing.resolve(), *fx, caller, *option],
                               check=True, stdout=stream, timeout=420)
            timings[name] = samples(path, rows, 16)
        print(json.dumps(timings, indent=2))
        summary["timing_sha256"] = digest(args.timing)
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "previous", "ablated", "check", "timing", "build"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    verify(parser.parse_args())

