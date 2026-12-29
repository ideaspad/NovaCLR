"""Replay selected managed or component comparisons with copied Windows x64 consumers."""

import argparse
import csv
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from assign import ROOT, SDK, digest, require, write_csv

TESTS = ROOT / "tests/compat"
# Consumer paths are relative to an existing, trusted single-config build.
EXES = {
    "array_ops": "tests/compat/array_ops/compat_array_ops.exe",
    "span_slice": "tests/compat/span_slice/compat_span_slice.exe",
    "dynamic_strings": "tests/compat/dynamic_strings/compat_dynamic_strings.exe",
    "virtual_delegates": "tests/compat/virtual_delegates/virtual_delegates.exe",
    "typed_delegates": "compat_typed_delegates.exe",
    "gc_lifetime": "tests/compat/gc_lifetime/gc_lifetime_test.exe",
    "monitor": "tests/compat/monitor/monitor_test.exe",
    "numeric": "compat_numeric_test.exe",
    "calendar_exec": "tests/compat/calendar_exec/compat_calendar_exec.exe",
    "linq_exec": "tests/compat/linq_exec/compat_linq_exec.exe",
}
SUMMARY = {
    "array_ops": "NovaCLR array_ops 45 wrappers 7020 rows 5994 exceptions",
    "span_slice": "NovaCLR span_slice 14 wrappers 864 rows 744 exceptions",
    "dynamic_strings": "TASK-032 dynamic strings OK rows=12082 exceptions=6090 batches=12082",
    "virtual_delegates": "virtual delegates: 232 calls including 40 exceptions",
    "typed_delegates": "delegates: 66640 list pairs, 3 type errors, bounds passed",
    "monitor": "Monitor differential OK: 3 rounds of 22 observations and native root checks",
    "numeric": "Compared 78336 .NET 10 integer results and exceptions",
    "gc_lifetime": "TEST-035 GC generations match 16 values + 3 rejection decisions",
    "calendar_exec": "NovaCLR C11 methods=4 valid=139986 samples=64 errors=18 OK",
    "linq_exec": "NovaCLR C11 methods=23 rows=506 nulls=45 invalid=48 overflows=4 bounds=11 OK",
}
HASH_MARKERS = {
    "array_ops": "ArrayProbe.dll ",
    "span_slice": "SliceProbe.dll ",
    "dynamic_strings": "DynamicStrings.dll ",
    "virtual_delegates": "DLL SHA-256 ",
    "typed_delegates": "reference SHA-256 ",
    "gc_lifetime": "Reference.dll ",
    "monitor": "reference=",
    "numeric": "vectors ",
    "calendar_exec": "CalendarExec.dll SHA256 ",
    "linq_exec": "LinqExec.dll SHA256 ",
}
HEADER = ("suite", "sdk", "runtime", "native_sha256", "source_sha256", "reference", "reference_sha256",
          "exit_code", "result")


def source_digest(suite):
    # Deterministic across checkout line endings. Include both the reference
    # driver and fixture, even when the command uses a checked-in test harness.
    folder = TESTS / suite
    items = [p for p in folder.rglob("*") if p.suffix in (".cs", ".csproj") or p.name == "verify.py"]
    if suite == "gc_lifetime":
        # The interactions driver compiles its own test project. Only hash
        # the files actually copied by the baseline lifetime driver.
        items = [folder / name for name in ("Reference.cs", "Generations.cs", "Reference.csproj", "verify.py")]
    if suite == "priority":
        # Only the original DLL and its oracle are run here. Independent
        # probes in subdirectories can mutate metadata in their own copies.
        items = [path for path in items if path.parent in (folder, folder / "oracle")]
    data = hashlib.sha256()
    for path in sorted(items):
        name = path.relative_to(folder)
        if not set(name.parts).intersection(("bin", "obj")):
            data.update(name.as_posix().encode() + b"\0" + path.read_bytes().replace(b"\r\n", b"\n") + b"\0")
    return data.hexdigest()


def runtime(suite):
    return "10.0.10" if suite in ("gc_lifetime", "virtual_delegates") else "10.0.14"


def capture(suite, native, output):
    require(SUMMARY[suite] in output.splitlines(), f"missing native result: {suite}")
    if suite == "gc_lifetime":
        require("TEST-035 GC full + incremental each match 24 lifetime observations" in output.splitlines(),
                "missing lifetime observations")
    values = re.findall(re.escape(HASH_MARKERS[suite]) + r"([0-9a-f]{64})\b", output)
    require(len(values) == 1, f"missing or ambiguous reference digest: {suite}")
    source = "vectors" if suite in ("numeric", "typed_delegates") else "dll"
    return [suite, SDK, runtime(suite), digest(native), source_digest(suite), source, values[0],
            "0", SUMMARY[suite]]


def validate(rows, suites=None):
    selected = set(EXES if suites is None else suites)
    require(selected and selected <= EXES.keys() and len(rows) == len(selected) and
            {r["suite"] for r in rows} == selected, "replay suite drift")
    for row in rows:
        suite = row["suite"]
        require(row["exit_code"] == "0" and row["result"] == SUMMARY[suite], "missing native pass")
        require(row["sdk"] == SDK and row["runtime"] == runtime(suite), "replay version drift")
        require(row["source_sha256"] == source_digest(suite), f"replay source changed: {suite}")
        require(row["reference"] == ("vectors" if suite in ("numeric", "typed_delegates") else "dll"),
                "wrong reference subject")
        for key in ("native_sha256", "reference_sha256"):
            require(re.fullmatch(r"[0-9a-f]{64}", row[key]) and row[key] != "0"*64, "invalid replay digest")
    return {r["suite"]: r for r in rows}


def archived():
    with (TESTS / "coverage/replay.csv").open(encoding="utf-8", newline="") as stream:
        return validate(list(csv.DictReader(stream)))


def run_suite(suite, build, work):
    work.mkdir()
    starting_digest = source_digest(suite)
    source = build / EXES[suite]
    native = work / source.name
    shutil.copyfile(source, native)
    env = {k: v for k, v in os.environ.items() if k.upper() not in ("PLATFORM", "LIB")}
    env.update(TEMP=str(work), TMP=str(work), PYTHONIOENCODING="utf-8")

    def run(*args):
        return subprocess.run(args, cwd=work, env=env, check=True, timeout=420, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace").stdout

    require(run("dotnet", "--version").strip() == SDK, "runtime SDK drift")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    if suite == "numeric":
        for name in ("Reference.csproj", "Program.cs"):
            shutil.copyfile(TESTS / suite / name, work / name)
        run("dotnet", "build", "Reference.csproj", "-c", "Release", "-o", "out",
            "-p:NuGetAudit=false", "-p:Platform=AnyCPU")
        log = run("dotnet", "exec", "--fx-version", runtime(suite), "out/Reference.dll", "vectors.txt")
        dotnet = Path(shutil.which("dotnet")).resolve().parent
        shared = dotnet / "shared/Microsoft.NETCore.App" / runtime(suite)
        core = shared / "System.Private.CoreLib.dll"
        facade = shared / "System.Runtime.dll"
        caller = work / "out/Reference.dll"
        log += "Caller " + digest(caller) + "\nRuntime " + digest(facade) + "\nCoreLib " + digest(core) + "\n"
        log += "vectors " + digest(work / "vectors.txt") + "\n"
        log += run(native, "vectors.txt", caller, facade, core)
        require("Managed CoreLib rows 27648" in log.splitlines(), "missing managed numeric vectors")
        require("Verified CoreLib throws 2251" in log.splitlines(), "missing CoreLib throw sites")
    else:
        log = run(sys.executable, "-B", TESTS / suite / "verify.py", "--native", native)
    (work / "run.txt").write_text(log, encoding="utf-8")
    row = capture(suite, native, log)
    require(row[HEADER.index("source_sha256")] == starting_digest,
            f"reference inputs changed during replay: {suite}")
    print(suite, row[-1], flush=True)
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--suite", choices=sorted(EXES), action="append",
                        help="rerun only this suite (repeat for multiple suites)")
    args = parser.parse_args()
    suites = args.suite or sorted(EXES)
    require(len(suites) == len(set(suites)), "duplicate requested suite")
    require(not args.out.exists(), "output already exists")
    args.out.mkdir(parents=True)
    rows = []
    for suite in suites:
        with tempfile.TemporaryDirectory(prefix="novaclr-replay-") as tmp:
            work = Path(tmp) / suite
            rows.append(run_suite(suite, args.build.resolve(), work))
            shutil.copyfile(work / "run.txt", args.out / (suite + ".txt"))
    validate([dict(zip(HEADER, row, strict=True)) for row in rows], suites)
    write_csv(args.out / "replay.csv", HEADER, rows)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.SubprocessError, ValueError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"Replay rejected: {error}")
