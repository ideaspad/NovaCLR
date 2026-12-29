"""BM-301 internal correctness and timing diagnostic. Usage in README.txt."""

import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import re
import shutil
import statistics
import tempfile
import uuid

from verify import run, verify

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
SOURCES = "base/sha256 bcl/net10/class_layout bcl/net10/corelib gc/heap interp/execute ir/program " \
          "metadata/assembly_refs metadata/image metadata/pe metadata/signature metadata/tables vm/dispatch/dispatch"
FLAGS = "/nologo /EHsc /std:c++17 /utf-8 /W4 /WX /O2 /GL- /DNDEBUG /MD"
CASES = ["direct", "virtual", "interface", "delegate", "box"]
SUMS = [4325376, -393216, -393216, -131072, 33423360]
OPS = 262144
HEADER = {
    "suite": "bm301-internal-v1", "mode": "diagnostic", "backend": "novaclr-interp",
    "corelib": "10.0.10/win-x64", "build": FLAGS, "ops": OPS, "seed": 37,
    "clock": "steady_clock ns", "warmups": 1, "timed_batches": 3,
    "columns": ["case", "target_entries", "boxes", "sum", "payload_bytes", "ns_or_new_bytes"],
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_hash():
    paths = {ROOT / "src" / (name + ".cpp") for name in SOURCES.split()}
    paths.update(HERE / name for name in ("dispatch_test.cpp", "allocation_probe.h",
                                          "Dispatch.cs", "Dispatch.csproj", "verify.py", "diagnose.py"))
    queue = list(paths)
    while queue:
        path = queue.pop()
        if path.suffix not in {".cpp", ".h"}:
            continue
        for include in re.findall(r'^#include "([^"]+)"', path.read_text(encoding="utf-8"), re.M):
            header = ROOT / "src" / include
            if not header.exists():
                header = path.parent / include
            if header not in paths:
                queue.append(header)
                paths.add(header)
    h = hashlib.sha256()
    for path in sorted(paths):
        h.update(path.relative_to(ROOT).as_posix().encode() + b"\0" + path.read_bytes() + b"\0")
    return h.hexdigest()


def build(work):
    files = [ROOT / "src" / (name + ".cpp") for name in SOURCES.split()]
    cl = ["cl.exe", *FLAGS.split(), f"/I{ROOT / 'src'}"]
    run([*cl, "/c", *files], work)
    objects = [work / (p.stem + ".obj") for p in files]
    binaries = {}
    for mode in ("check", "clock", "allocation"):
        defines = [] if mode == "check" else ["/DNOVACLR_DISPATCH_DIAGNOSTIC"]
        if mode == "allocation":
            defines.append("/DNOVACLR_DISPATCH_ALLOCATIONS")
        binary = work / (mode + ".exe")
        run([*cl, *defines, HERE / "dispatch_test.cpp", *objects, f"/Fe{binary}"], work)
        binaries[mode] = binary
    return binaries


def orders():
    rng = random.Random(HEADER["seed"])
    for index in range(8):
        yield [i for _ in range(4 if index < 7 else 2) for i in rng.sample(range(5), 5)]


def collect(work):
    import winreg

    require(os.environ.get("VSCMD_ARG_TGT_ARCH") == "x64", "Use MSVC x64 Developer PowerShell")
    initial = source_hash()
    binaries = build(work)
    sdk, dll, core = verify(binaries["check"], work)
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    artifacts = {**binaries, "dll": dll, "core": core, "pdb": dll.with_suffix(".pdb")}
    report = {
        **HEADER, "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "revision": run(["git", "rev-parse", "HEAD"], ROOT)[0],
        "source_sha256": initial, "sha256": {k: digest(v) for k, v in artifacts.items()},
        "cpu": cpu, "logical_cpus": os.cpu_count(), "os": platform.platform(),
        "toolset": os.environ["VCToolsVersion"], "sdk": sdk, "processes": [],
    }
    for index, order in enumerate(orders()):
        mode = "clock" if index < 7 else "allocation"
        lines = run([binaries[mode], dll, core, "".join(map(str, order))], work)
        rows = []
        for line in lines:
            name, *values = line.split()
            rows.append([name, *map(int, values)])
        report["processes"].append({"id": uuid.uuid4().hex, "mode": mode, "rows": rows})
        print(mode, index + 1, "batches", len(rows), flush=True)
    require(initial == source_hash(), "Source changed while collecting")
    return report


def replay(report):
    require(all(report.get(key) == value for key, value in HEADER.items()), "Unexpected settings")
    hashes = report["sha256"]
    require(set(hashes) == {"check", "clock", "allocation", "dll", "core", "pdb"}, "Missing artifact")
    require(all(re.fullmatch("[0-9a-f]{64}", value)
                for value in [*hashes.values(), report["source_sha256"]]), "Invalid SHA-256")
    require(hashes["core"] == "76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9",
            "Unexpected implementation")
    require(report["sdk"].startswith("10.") and report["toolset"] and report["cpu"] and
            report["logical_cpus"] > 0 and report["os"].startswith("Windows") and
            re.fullmatch("[0-9a-f]{40}", report["revision"]), "Invalid build information")
    require(datetime.datetime.fromisoformat(report["created_utc"]).utcoffset() == datetime.timedelta(),
            "Non-UTC timestamp")
    processes = report["processes"]
    require(len(processes) == len({p["id"] for p in processes}) == 8, "Missing or duplicate process")
    medians = {name: [] for name in CASES}
    native_bytes = {}
    for index, (process, order) in enumerate(zip(processes, orders(), strict=True)):
        timed = index < 7
        require(process["mode"] == ("clock" if timed else "allocation") and
                re.fullmatch("[0-9a-f]{32}", process["id"]), "Wrong mode or ID")
        batches = {name: [] for name in CASES}
        for batch, (row, case) in enumerate(zip(process["rows"], order, strict=True)):
            name = CASES[case]
            boxes = OPS if name == "box" else 0
            require(all(type(value) is int for value in row[1:]) and
                    row[:-1] == [name, OPS, boxes, SUMS[case], 4 * boxes], "Invalid results or order")
            amount = row[-1]
            require(amount > 0 if timed else amount >= 4 * boxes, "Invalid duration or allocation")
            if batch >= len(CASES):
                batches[name].append(amount / OPS)
        for name, values in batches.items():
            if timed:
                medians[name].append(statistics.median(values))
            else:
                native_bytes[name], = values
    print("case        ns/op    rMAD    managed payload B/op    C++ new B/op")
    for name, samples in medians.items():
        median = statistics.median(samples)
        mad = statistics.median(abs(x - median) for x in samples) / median
        print(f"{name:10} {median:7.2f} {mad:7.2%} {4 if name == 'box' else 0:22} {native_bytes[name]:15.2f}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["collect", "verify"])
    parser.add_argument("path", type=Path)
    args = parser.parse_args()
    if args.command == "verify":
        replay(json.loads(args.path.read_text(encoding="utf-8")))
        return
    require(not args.path.exists(), "Choose a new file")
    work = Path(tempfile.mkdtemp(prefix="novaclr-bm301-"))
    try:
        report = collect(work)
        replay(report)
        with args.path.open("x", encoding="utf-8") as dest:
            json.dump(report, dest, separators=(",", ":"))
            dest.write("\n")
    except BaseException:
        print("Failed diagnostic retained in", work)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
