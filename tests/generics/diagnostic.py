"""BM-302 internal MethodSpec diagnostic. Use MSVC x64 Developer PowerShell to collect."""

import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import tempfile

from verify import build


ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
SOURCES = "base/sha256 metadata/pe metadata/tables metadata/assembly_refs metadata/image metadata/signature " \
          "interp/execute ir/program gc/heap vm/semantics/instances vm/generics/execute"
FLAGS = "/nologo /EHsc /std:c++17 /utf-8 /W4 /WX /O2 /GL- /DNDEBUG /MD"
FORMAT = "novaclr-generics-internal-v1"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inputs():
    paths = {ROOT / f"src/{name}.cpp" for name in SOURCES.split()}
    paths.update(HERE / f for f in ("Program.cs", "GenericCases.csproj", "verify.py",
                                    "diagnostic.cpp", "diagnostic.py"))
    # A change to a private header (including the interpreter's frame layout)
    # must invalidate the sample even if no translation unit changed.
    queue = list(paths)
    while queue:
        path = queue.pop()
        if path.suffix not in {".cpp", ".h", ".inc"}:
            continue
        for include in re.findall(r'^\s*#\s*include\s+"([^"]+)"', path.read_text(encoding="utf-8"), re.M):
            header = path.parent / include
            if not header.is_file():
                header = ROOT / "src" / include
            header = header.resolve(strict=True)
            if header not in paths:
                paths.add(header)
                queue.append(header)
    return {p.relative_to(ROOT).as_posix(): digest(p) for p in sorted(paths)}


def collect(work):
    import winreg

    if os.environ.get("VSCMD_ARG_TGT_ARCH") != "x64":
        raise RuntimeError("Use MSVC x64 Developer PowerShell")
    before = inputs()
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET SDK 10")
    dll, calls = build(work / "base", False)
    cl = ["cl.exe", *FLAGS.split(), f"/I{ROOT / 'src'}"]
    # Both the interpreter and the generic VM have an execute.cpp.
    subprocess.run([*cl, "/c", ROOT / "src/vm/generics/execute.cpp", "/Fogeneric.obj"],
                   cwd=work, check=True, timeout=180)
    sources = [ROOT / f"src/{name}.cpp" for name in SOURCES.split()[:-1]]
    exe = work / "diagnostic.exe"
    subprocess.run([*cl, *sources, HERE / "diagnostic.cpp", "generic.obj", f"/Fe{exe}"],
                   cwd=work, check=True, timeout=240)
    runs = []
    for index in range(7):
        text = subprocess.check_output([exe, dll, calls, str(index % 2)], cwd=work, text=True, timeout=60)
        batch = []
        for line in text.splitlines():
            case, *fields = line.split()
            keys = ["spec", "method", "first_ns", "repeat_ns", "count", "steps"]
            batch.append({"case": case, **dict(zip(keys, map(int, fields), strict=True))})
        runs.append(batch)
    if before != inputs():
        raise RuntimeError("Sources changed during collection")
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                        r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    return {
        "format": FORMAT, "created": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "base": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True,
                                        timeout=30).strip(),
        "sdk": sdk, "reference": "10.0.10", "toolset": os.environ["VCToolsVersion"],
        "flags": FLAGS, "cpu": cpu, "os": platform.platform(), "input_sha256": before,
        "dll_sha256": digest(dll), "calls_sha256": digest(calls), "exe_sha256": digest(exe),
        "scope": [
            "NovaCLR internal Session::invoke only. One session per case. No wrapper or ABI.",
            "First call includes binding, verification, IR and execution. Repeats include checks.",
            "No timed module load, session construction, object allocation or garbage collection.",
            "Seven processes, alternating order, no outliers dropped. Background load uncontrolled.",
        ],
        "runs": runs,
    }


def replay(data):
    if data["format"] != FORMAT or data["flags"] != FLAGS or len(data["runs"]) != 7:
        raise ValueError("Unexpected record settings")
    if data["input_sha256"] != inputs():
        print("Current input differs from this archive")
    samples = {"i32": [], "object": []}
    sites = {}
    for i, batch in enumerate(data["runs"]):
        order = ["i32", "object"] if i % 2 == 0 else ["object", "i32"]
        if [row["case"] for row in batch] != order:
            raise ValueError("Unexpected sample order")
        for row in batch:
            case = row["case"]
            site = (row["spec"], row["method"])
            if (site != sites.setdefault(case, site) or site[0] >> 24 != 43 or site[1] >> 24 != 6 or
                    row["count"] != 65536 or row["steps"] != 131072 or
                    row["first_ns"] <= 0 or row["repeat_ns"] <= 0):
                raise ValueError("Invalid sample")
            samples[case].append((row["first_ns"], row["repeat_ns"] / row["count"]))
    if sites["i32"][0] == sites["object"][0] or sites["i32"][1] != sites["object"][1]:
        raise ValueError("Expected two MethodSpecs for one definition")
    for case, values in samples.items():
        for kind, series in zip(("first", "repeat"), zip(*values), strict=True):
            print(f"{case} {kind}: {statistics.median(series):.2f} ns/op "
                  f"(range {min(series):.2f}..{max(series):.2f})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path)
    parser.add_argument("--collect", action="store_true")
    args = parser.parse_args()
    if args.collect:
        if args.record.exists():
            raise FileExistsError("Use a new output filename")
        with tempfile.TemporaryDirectory(prefix="novaclr-generic-metrics-") as directory:
            report = collect(Path(directory))
            replay(report)
            with args.record.open("x", encoding="utf-8", newline="\n") as output:
                print(json.dumps(report, indent=2), file=output)
    else:
        replay(json.loads(args.record.read_text(encoding="utf-8")))
