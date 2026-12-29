"""Collect a Windows x64 NovaCLR scalar diagnostic or verify it offline."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import uuid

from jsonschema import Draft202012Validator, ValidationError

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = ROOT / "docs/contracts/native-benchmark.schema.json"
HERE = ROOT / "benchmarks/native"
IR_TEST = ROOT / "tests/benchmark_native/ir_metrics.cpp"
PROBE = ROOT / "docs/examples/Probe"
PLAN = ("empty", "c", "interp", "startup", "ir")
SEED = 37
COMPILER = ["/nologo", "/W4", "/WX", "/utf-8", "/MD", "/O2", "/GL-"]


def corpus():
    lines = ["public static class Work", "{"]
    for i in range(128):
        lines.append(f"    public static int Short{i}(int x) => unchecked(x + {1000 + i});")
        lines.extend([f"    public static int Dense{i}(int x)", "    {"])
        for j in range(8):
            lines.append(f"        if (x < {1001 + j}) return {2000 + 10*i + j};")
        lines.extend([f"        return {2008 + 10*i};", "    }"])
    return "\n".join(lines + ["}", ""])


def schedule():
    rng = random.Random(SEED)
    for index in range(1, 11):
        order = list(PLAN) if index <= 7 else ["startup"]
        rng.shuffle(order)
        for path in order:
            yield index, path


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def check_ir(key, group):
    # Release C# 14. Each short conditional skips ldc.i4 and ret (6 bytes).
    dense = key == "dense"
    blocks = 17 if dense else 1
    offsets = ([14*j + d for j in range(8) for d in (0, 1, 6, 8, 13)] + [112, 117]
               if dense else [0, 1, 6, 7])
    for i, row in enumerate(group["rows"]):
        expected = 2000 + 10*i + i % 9 if dense else 2000 + i + i % 9
        wanted = [key.capitalize() + str(i), expected, expected, blocks, offsets[-1]+1, *offsets]
        require(row == wanted, f"BM-103 {key}[{i}] expected {wanted}, got {row}")
    # The v1 payload is pinned to the actual x64 Instruction/Block layout.
    require(group["ir_bytes"] == 128 * (len(offsets)*28 + blocks*12), f"BM-103 {key} IR bytes")


def verify(data):
    validator = Draft202012Validator(json.loads(SCHEMA.read_text(encoding="utf-8")))
    validator.validate(data)
    seen = {data["series_id"]}
    frequency = data["processes"][0]["frequency"]
    for (index, path), row in zip(schedule(), data["processes"], strict=True):
        require(row["round"] == index and row["path"] == path, "invalid launch order")
        require(row["run_id"] not in seen, "duplicate run")
        seen.add(row["run_id"])
        require(row["frequency"] == frequency, "mixed clock frequency")
        if path == "ir":
            for key in ("short", "dense"):
                check_ir(key, row[key])
        elif path == "startup":
            require(row["results"] == [4, 10], "BM-102 results")
        else:
            inputs = (-2**31, -1, 0, 1, 4, 10, 11, 2**31 - 1)
            checksum = 8192 * sum(x if path == "empty" else max(0, min(x, 10)) for x in inputs)
            require(row["preflight"] == row["checksum"] == checksum, f"BM-101 {path} checksum")


def summary(data):
    rows = data["processes"]
    scale = 1e9 / rows[0]["frequency"]
    print("NovaCLR diagnostics, process medians, no ranking")
    for path in PLAN[:3]:
        values = [r["ticks"] * scale / r["ops"] for r in rows if r["path"] == path]
        print(f"BM-101 {path} {median(values):.3f} ns/op")
    starts = [r for r in rows if r["path"] == "startup"]
    for i, label in enumerate(("create", "load", "resolve", "first", "second")):
        print(f"BM-102 {label} {median(r['ticks'][i] for r in starts)*scale/1e6:.6f} ms")
    print(f"BM-102 peak working set max {max(r['peak_bytes'] for r in starts)} bytes")
    for key in ("short", "dense"):
        groups = [r[key] for r in rows if r["path"] == "ir"]
        for field in ("resolve_ticks", "repeat_resolve_ticks", "compile_ticks",
                      "invoke_ticks", "repeat_invoke_ticks"):
            value = median(g[field] for g in groups) * scale / 128000
            print(f"BM-103 {key} {field[:-6]} {value:.3f} us/method")
        print(f"BM-103 {key} {groups[0]['ir_bytes']} IR bytes, 128/128 cached")


def digest(*files):
    return hashlib.sha256(b"\0".join(f.read_bytes() for f in files)).hexdigest()


def snapshot(work):
    # Build exactly the source set hashed, even in a changing checkout.
    root = work / "source"
    paths = [ROOT / "CMakeLists.txt", ROOT / "docs/contracts/novaclr.h"]
    paths += sorted(p for p in (ROOT / "src").rglob("*") if p.suffix in {".cpp", ".h"})
    paths += [HERE / "host.c", IR_TEST]
    for path in paths:
        dest = root / path.relative_to(ROOT)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, dest)
    return digest(*(root / path.relative_to(ROOT) for path in paths[:-2]))


def command(work, *args):
    result = subprocess.run(args, cwd=work, check=True, timeout=300, stdout=subprocess.PIPE)
    return result.stdout.decode("utf-8", errors="replace").strip()


def build(work):
    for name in ("Probe", "Work"):
        folder = work / name
        folder.mkdir()
        project = (PROBE / "Probe.csproj").read_text(encoding="utf-8")
        if name == "Probe":
            shutil.copyfile(PROBE / "Program.cs", folder / "Program.cs")
        else:
            project = project.replace("Exe", "Library").replace("/Probe", "/Work")
            (folder / "Work.cs").write_text(corpus(), encoding="utf-8", newline="\n")
        (folder / f"{name}.csproj").write_text(project, encoding="utf-8", newline="\n")
        command(folder, "dotnet", "build", "-c", "Release", "-o", "publish")
        shutil.copyfile(folder / f"publish/{name}.dll", work / f"{name}.dll")
    command(work, "cmake", "-G", "Ninja", "-S", "source", "-B", "build", "-DBUILD_TESTING=OFF",
            "-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl", "-DCMAKE_BUILD_TYPE=Release")
    command(work, "cmake", "--build", "build", "--target", "novaclr", "--parallel", "3")
    command(work, "cl", *COMPILER, "/TC", "/std:c11", "/I", "source/docs/contracts",
            "source/benchmarks/native/host.c", "/Fehost.exe", "/link", "build/novaclr.lib", "psapi.lib")
    command(work, "cl", *COMPILER, "/std:c++17", "/EHsc", "/I", "source/docs/contracts",
            "/I", "source/src", "source/tests/benchmark_native/ir_metrics.cpp",
            "/Feir.exe", "/link", "build/novaclr.lib")


def collect(host, output):
    require(not output.exists(), "output exists")
    require(platform.system() == "Windows" and platform.machine() == "AMD64", "Windows x64 only")
    require(not any(os.environ.get(k) for k in ("CL", "_CL_", "LINK", "CFLAGS", "CXXFLAGS")),
            "remove local compiler/linker overrides")
    work = Path(tempfile.mkdtemp(prefix="novaclr-native-"))
    try:
        source = snapshot(work)
        build(work)
        raw = []
        data = dict(format=1, suite="native-scalar-v1", mode="diagnostic", runtime="novaclr",
                    backend="interpreter", target="windows-x64", clock="QPC",
                    cache="fresh-process-disk-uncontrolled", seed=SEED,
                    series_id=uuid.uuid4().hex, created_utc=datetime.now(timezone.utc).isoformat(),
                    host_label=host, os=platform.platform(), cpu=platform.processor(),
                    logical_cpus=os.cpu_count(), sdk=command(work, "dotnet", "--version"),
                    revision=command(ROOT, "git", "rev-parse", "HEAD") if (ROOT / ".git").exists()
                    else "snapshot", runtime_sha256=source,
                    harness_sha256=digest(Path(__file__), work / "source/benchmarks/native/host.c",
                                          work / "source/tests/benchmark_native/ir_metrics.cpp", SCHEMA),
                    input_sha256=digest(work / "Probe/Program.cs", work / "Probe/Probe.csproj",
                                        work / "Work/Work.cs", work / "Work/Work.csproj"),
                    artifacts={p: digest(work / p) for p in ("Probe.dll", "Work.dll", "host.exe",
                                                              "ir.exe", "build/novaclr.lib")},
                    build="MSVC Release /O2 /MD no-LTO", processes=raw)
        for index, path in schedule():
            args = ["ir.exe"] if path == "ir" else ["host.exe", path]
            row = json.loads(command(work, work / args[0], *args[1:]))
            row.update(round=index, run_id=uuid.uuid4().hex)
            raw.append(row)
        verify(data)
        output.parent.mkdir(exist_ok=True, parents=True)
        with output.open("x", encoding="utf-8") as stream:
            json.dump(data, stream, ensure_ascii=False)
            stream.write("\n")
    except Exception:
        print(f"Retained failed build: {work}", file=sys.stderr)
        raise
    shutil.rmtree(work)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    capture = commands.add_parser("collect")
    capture.add_argument("--host", required=True)
    capture.add_argument("--out", required=True, type=Path)
    commands.add_parser("verify").add_argument("report", type=Path)
    args = parser.parse_args()
    try:
        if args.action == "collect":
            data = collect(args.host, args.out)
        else:
            data = json.loads(args.report.read_text(encoding="utf-8"))
            verify(data)
        summary(data)
        return 0
    except ValidationError as exc:
        print(f"Rejected at {exc.json_path}: {exc.validator}", file=sys.stderr)
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        if getattr(exc, "stdout", None):
            print(exc.stdout.decode("utf-8", errors="replace"), file=sys.stderr)
        print(exc, file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
