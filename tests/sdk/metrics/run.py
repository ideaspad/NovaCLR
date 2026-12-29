"""TASK-010 batch SDK diagnostics. Windows x64 Developer PowerShell, Python 3.11+.

python -B tests/sdk/metrics/run.py collect PACKAGE --sha256 TRUSTED_DIGEST --host lab01 --out NEW.json
python -B tests/sdk/metrics/run.py verify NEW.json

Use a trusted local package built by tools/sdk/local_sdk.py, its separate pin and
matching sources. Never run while the package is being changed. Collection checks
the SDK before linking. Verification replays the recorded values without executing
any commands in the report. Exit 0 means diagnostic completed, 1 means rejected,
2 means bad arguments. New collections use sdk-batch-v1 and SDK format 3.
Historical sdk-scalar-v1 reports are replay-only. The two suites use different
timing boundaries and cannot be compared. Full BCL/AOT sizes are separate.
"""

import argparse
from datetime import datetime, timezone
import io
import json
import os
from pathlib import Path
import platform
import random
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
from uuid import uuid4, UUID
import zipfile
import zlib

HERE = Path(__file__).resolve().parent
SDK_DIR = HERE.parents[2] / "tools/sdk"
sys.path.insert(0, str(SDK_DIR))
import local_sdk as sdk

ITEMS = 65536
SEED = 37
WIDTHS = (1, 64, 1024)
ROUNDS = 7
WARMUPS = 5
BATCHES = 11
FIELDS = ["host_groups", "abi_calls", "checksum", "encode", "copy", "execute", "decode", "total"]
FLAGS = ["/nologo", "/TC", "/std:c11", "/MD", "/O2", "/GL-", "/Z7", "/W4", "/WX", "/utf-8"]
LINK = ["/nologo", "/MACHINE:X64", "/INCREMENTAL:NO", "/OPT:REF,ICF", "/OUT:host.exe"]
SYMBOLS = ["/DEBUG:FULL", "/PDB:host.pdb", "/PDBALTPATH:host.pdb"]
SCALAR_SCOPE = {
    "suite": "sdk-scalar-v1", "mode": "diagnostic", "backend": "NovaCLR-static scalar interpreter",
    "BM-601": "partial: empty, VM, C01/C02 and local development SDK",
    "BM-602": "partial: host groups, one novaclr_invoke_i32 per item",
    "not_run": ["BCL and AOT packages absent", "VM batch entry absent in ABI v1",
                "no runtime PDB or stripped static archive pair"],
    "rounds": ROUNDS, "seed": SEED, "warmups": WARMUPS, "batches": BATCHES, "items": ITEMS,
    "tick_source": "QueryPerformanceCounter", "sample_columns": FIELDS,
    "compile": FLAGS, "link": LINK, "debug": SYMBOLS, "release": ["/DEBUG:NONE"],
    "transport": "ZIP DEFLATE 9, sorted paths, fixed timestamps",
}
BATCH_SCOPE = {
    "suite": "sdk-batch-v1", "mode": "diagnostic", "backend": "NovaCLR-static scalar interpreter",
    "BM-601": "partial: empty, VM, C01/C02 and local development SDK",
    "BM-602": "one novaclr_invoke_i32_batch per group of 1, 64 or 1024 rows",
    "input": "Probe.Clamp(((37*i+37) mod 256)-64, 100), i=0..65535",
    "layout": "row-major, 2 i32 in, 1 i32 out, every result checked",
    "timing": "five QPC reads per pass: encode all, copy all, batch ABI loop, decode all",
    "not_run": ["Full BCL and AOT package sizes outside this suite"],
    "rounds": ROUNDS, "seed": SEED, "warmups": WARMUPS, "batches": BATCHES, "items": ITEMS,
    "tick_source": "QueryPerformanceCounter",
    "sample_columns": ["width", *FIELDS[1:], "sum_of_result_times_one_based_index"],
    "compile": FLAGS, "link": LINK, "debug": SYMBOLS, "release": ["/DEBUG:NONE"],
    "transport": "ZIP DEFLATE 9, sorted paths, fixed timestamps",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def order():
    rng = random.Random(SEED)
    for index in range(1, ROUNDS + 1):
        widths = list(WIDTHS)
        rng.shuffle(widths)
        for width in widths:
            yield index, width


def archive(files):
    # Measure uncompressed bytes and the entire transport, including ZIP headers.
    stream = io.BytesIO()
    records = {}
    with zipfile.ZipFile(stream, "w") as zipped:
        for name, path in sorted(files.items()):
            data = path.read_bytes()
            zipped.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED, compresslevel=9)
            records[name] = [len(data), sdk.digest(data)]
    data = stream.getvalue()
    return {"files": records, "zip_bytes": len(data), "zip_sha256": sdk.digest(data)}


def compile_host(package, folder, variant):
    folder.mkdir()
    source = {"probe": package / sdk.SAMPLE, "batch": HERE / "batch.c"}.get(variant, HERE / "host.c")
    shutil.copyfile(source, folder / "host.c")
    flags = ["/DWITH_VM"] if variant == "vm" else []
    sdk.run(folder, "cl", *FLAGS, *flags, "/I", package / "include", "/c", "host.c")


def link_host(package, folder, variant, debug):
    library = [] if variant == "empty" else [package / sdk.LIB]
    force = ["/INCLUDE:" + name for name in sdk.SYMBOLS] if variant == "vm" else []
    sdk.run(folder, "link", *LINK, *(SYMBOLS if debug else ["/DEBUG:NONE"]),
            *force, "host.obj", *library)


def launch(folder, *args):
    system = os.environ["SystemRoot"]
    env = {"SystemRoot": system, "PATH": str(Path(system) / "System32")}
    return sdk.run(folder, folder / "host.exe", *args, env=env).splitlines()


def sizes(package, work):
    result = {}
    for variant in ("empty", "vm", "probe"):
        folder = work / variant
        compile_host(package, folder, variant)
        files = {"host.exe": folder / "host.exe"}
        args = []
        if variant == "probe":
            files["Probe.dll"] = folder / "Probe.dll"
            shutil.copyfile(package / sdk.PROBE, files["Probe.dll"])
            args.append("Probe.dll")
        result[variant] = {}
        for debug in (True, False):
            link_host(package, folder, variant, debug)
            expected = [sdk.EXPECTED] if variant == "probe" else []
            require(launch(folder, *args) == expected, f"{variant} self-check failed")
            if debug:
                result[variant]["raw"] = archive({**files, "host.pdb": folder / "host.pdb"})
                (folder / "host.pdb").unlink()
            else:
                result[variant]["stripped"] = archive(files)
    result["sdk"] = archive({name: package / name for name in (*sdk.FILES, "manifest.json")})
    return result


def collect(args, work):
    package = args.package.absolute()
    require(not args.out.exists(), "choose a new report path")
    require(not args.out.resolve().is_relative_to(package.resolve()), "keep the SDK read-only")
    require(re.fullmatch(r"[A-Za-z0-9_-]{1,40}", args.host), "invalid anonymous host label")
    check = work / "check"
    check.mkdir()
    sdk.verify(package, args.sha256, check)
    manifest = json.loads((package / "manifest.json").read_bytes())
    require(manifest["format"] == 3, "batch measurements require an SDK format 3 package")
    require(manifest["configuration"] == "Release /MD /O2", "need the /O2 package")
    size = sizes(package, work)
    folder = work / "batch"
    compile_host(package, folder, "batch")
    link_host(package, folder, "batch", False)
    shutil.copyfile(package / sdk.PROBE, folder / "Probe.dll")
    evidence = {
        "scope": BATCH_SCOPE, "series_id": str(uuid4()), "created_utc": datetime.now(timezone.utc).isoformat(),
        "host": args.host, "cpu": platform.processor(), "os": platform.platform(),
        "logical_cpus": os.cpu_count(), "python": platform.python_version(), "zlib": zlib.ZLIB_RUNTIME_VERSION,
        "manifest": manifest, "package_sha256": args.sha256, "sizes": size,
        "tools": {path.name: sdk.digest(path.read_bytes()) for path in
                  (HERE / "batch.c", HERE / "host.c", HERE / "run.py", SDK_DIR / "local_sdk.py")},
        "runner_sha256": sdk.digest((folder / "host.exe").read_bytes()), "runs": [],
    }
    for index, width in order():
        frequency, *lines = launch(folder, str(width))
        evidence["runs"].append({
            "run_id": str(uuid4()), "round": index, "width": width, "frequency": int(frequency),
            "samples": [list(map(int, line.split())) for line in lines],
        })
    return evidence


def check_hash(value):
    require(re.fullmatch("[0-9a-f]{64}", value), "invalid SHA-256")


def check_archive(record, names):
    require(set(record) == {"files", "zip_bytes", "zip_sha256"}, "bad archive")
    require(set(record["files"]) == names, "bad package inventory")
    check_hash(record["zip_sha256"])
    for size, digest in record["files"].values():
        require(type(size) is int and size > 0, "missing file size")
        check_hash(digest)
    require(type(record["zip_bytes"]) is int and record["zip_bytes"] > 0, "missing ZIP size")
    return sum(size for size, _ in record["files"].values())


def check_sizes(report, batch):
    manifest = report["manifest"]
    pin = sdk.digest(sdk.encode(manifest))
    require(pin == report["package_sha256"], "incorrect manifest digest")
    require(manifest["abi"] == 1 and manifest["profile"] == "local-C01-C02" and
            manifest["backend"] == "NovaCLR-static" and manifest["target"] == "windows-x64" and
            manifest["configuration"] == "Release /MD /O2" and manifest["bcl"] is None and
            manifest["aot"] is None and manifest["host_stdout"] == sdk.EXPECTED, "wrong package")
    check_hash(manifest["inputs_sha256"])
    sizes = report["sizes"]
    require(set(sizes) == {"sdk", "empty", "vm", "probe"}, "bad size matrix")
    package = sizes["sdk"]
    # Historical measurements are data only. Never authorize execution of a
    # retired package via this replay path. Collection always uses sdk.verify.
    require(type(manifest["format"]) is int, "invalid SDK format")
    if batch:
        require(manifest["format"] == 3 and manifest["license"] == "MIT" and
                manifest["product_enabled"] is False and manifest["batch_stdout"] == sdk.BATCH_EXPECTED
                and manifest["batch_imports"], "wrong batch package")
        files = set(sdk.FILES)
    elif manifest["format"] == 1:
        require(manifest["redistribution"] == "blocked", "invalid historical license")
        files = {"LICENSE-REVIEW.txt", "USAGE.txt", "examples/Probe.dll",
                 "examples/scalar_consumer.c", "include/novaclr.h",
                 "lib/novaclr.lib", "symbols.txt"}
    else:
        require(manifest["format"] == 2 and manifest["license"] == "MIT" and
                manifest["product_enabled"] is False, "invalid SDK license or format")
        files = {"LICENSE", "THIRD_PARTY_NOTICES.txt", "USAGE.txt", "examples/Probe.dll",
                 "examples/scalar_consumer.c", "include/novaclr.h", "lib/novaclr.lib", "symbols.txt"}
    total = check_archive(package, files | {"manifest.json"})
    require(set(manifest["sha256"]) == files, "incomplete SDK")
    for filename, digest in {**manifest["sha256"], "manifest.json": pin}.items():
        require(digest == package["files"][filename][1], "component hash mismatch")
    lines = [f"BM-601 SDK bytes={total} zip={package['zip_bytes']}"]
    previous = 0
    for name in ("empty", "vm", "probe"):
        names = {"host.exe"}
        record = sizes[name]
        require(set(record) == {"raw", "stripped"}, "missing host variant")
        if name == "probe":
            names.add("Probe.dll")
            for variant in record.values():
                require(variant["files"]["Probe.dll"] == package["files"][sdk.PROBE], "input mismatch")
        raw = check_archive(record["raw"], names | {"host.pdb"})
        stripped = check_archive(record["stripped"], names)
        compressed = record["stripped"]["zip_bytes"]
        lines.append(f"BM-601 {name} raw={raw} stripped={stripped} zip={compressed} "
                     f"delta={compressed - previous if previous else 0}")
        previous = compressed
    return lines


def verify(report):
    require(set(report) == {"scope", "series_id", "created_utc", "host", "cpu", "os", "logical_cpus",
                            "python", "zlib", "manifest", "package_sha256", "sizes", "tools",
                            "runner_sha256", "runs"}, "missing or unexpected report fields")
    batch = report["scope"] == BATCH_SCOPE
    require(batch or report["scope"] == SCALAR_SCOPE, "wrong suite or measurement plan")
    require(set(report["tools"]) == {"batch.c", "host.c", "run.py", "local_sdk.py"}, "missing tools")
    for digest in (*report["tools"].values(), report["runner_sha256"]):
        check_hash(digest)
    require(datetime.fromisoformat(report["created_utc"]).tzinfo == timezone.utc, "need UTC")
    require(all(report[key] for key in ("host", "os", "cpu", "logical_cpus", "python", "zlib")),
            "missing environment fields")
    lines = check_sizes(report, batch)
    ids = {UUID(report["series_id"])}
    # Each odd multiplier permutes a complete 256-element input period.
    repeats = ITEMS // 256
    expected = (sum(range(101)) + 91 * 100) * repeats
    # Add the offset of each repeated 256-row period independently of the C loop.
    first_period = sum(i * min(100, max(0, (37 * i % 256) - 64)) for i in range(1, 257))
    weighted = repeats * first_period + expected * 256 * (repeats - 1) // 2
    medians = {width: [] for width in WIDTHS}
    shortest = {width: float("inf") for width in WIDTHS}
    require(len(report["runs"]) == ROUNDS * len(WIDTHS), "incomplete run matrix")
    frequency = report["runs"][0]["frequency"]
    require(type(frequency) is int and frequency > 0, "bad clock")
    for run, (index, width) in zip(report["runs"], order(), strict=True):
        require(set(run) == {"run_id", "round", "width", "frequency", "samples"}, "bad run fields")
        require(all(type(run[key]) is int for key in ("round", "width", "frequency")), "bad run type")
        run_id = UUID(run["run_id"])
        require(run_id not in ids and run["round"] == index and run["width"] == width, "bad run order")
        ids.add(run_id)
        samples = run["samples"]
        require(run["frequency"] == frequency and len(samples) == WARMUPS + BATCHES, "bad sampling")
        for row in samples:
            require(len(row) == len(report["scope"]["sample_columns"]) and
                    all(type(x) is int and x >= 0 for x in row), "bad ticks")
            if batch:
                require(row[:3] == [width, ITEMS // width, expected], "wrong width, calls or result")
                require(row[8] == weighted, "wrong ordered output checksum")
                require(sum(row[3:7]) == row[7] and min(row[3:7]) > 0, "bad batch stage timing")
            else:
                require(row[:3] == [ITEMS // width, ITEMS, expected], "wrong groups, calls or result")
                require(row[5] > 0 and sum(row[3:7]) <= row[7], "impossible stage timing")
        shortest[width] = min(shortest[width], min(row[7] for row in samples[WARMUPS:]))
        medians[width].append([median(row[k] for row in samples[WARMUPS:]) * 1e9 / frequency
                               for k in range(3, 8)])
    for width, observations in medians.items():
        stages = [median(column) for column in zip(*observations)]
        total = stages[-1]
        mad = median(abs(row[-1] - total) for row in observations) / total
        per_item = " ".join(f"{key}={value / ITEMS:.3f}" for key, value in zip(FIELDS[3:], stages))
        calls = ITEMS // width if batch else ITEMS
        lines.append(f"BM-602 width={width} calls={calls} ns/item {per_item} "
                     f"ns/group={total * width / ITEMS:.3f} loop_ms={total / 1e6:.3f} MAD={mad:.2%}"
                     + (f" ABI_loop_ms={stages[2] / 1e6:.3f} ABI_ns/call={stages[2] / calls:.3f}"
                        if batch else ""))
        if batch and (mad > 0.05 or shortest[width] * 1000 < frequency):
            lines.append(f"width={width} REMEASURE before comparisons (noise or sub-ms pass)")
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    take = modes.add_parser("collect")
    take.add_argument("package", type=Path)
    take.add_argument("--sha256", required=True)
    take.add_argument("--out", type=Path, required=True)
    take.add_argument("--host", required=True)
    modes.add_parser("verify").add_argument("out", type=Path)
    args = parser.parse_args()
    if args.mode == "collect":
        with tempfile.TemporaryDirectory(prefix="NovaCLR-metrics-") as work:
            report = collect(args, Path(work))
            lines = verify(report)
            with args.out.open("x", encoding="utf-8") as output:
                json.dump(report, output, separators=(",", ":"))
                output.write("\n")
    else:
        report = json.loads(args.out.read_text(encoding="utf-8"))
        lines = verify(report)
    print(*lines, *report["scope"]["not_run"], sep="\n")


if __name__ == "__main__":
    try:
        main()
    except (KeyError, IndexError, TypeError, ValueError, OSError, RuntimeError,
            AttributeError, subprocess.SubprocessError) as error:
        sys.exit(f"SDK measurement rejected: {error}")
