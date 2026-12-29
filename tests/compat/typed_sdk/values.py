"""TASK-052. Freeze four managed fixtures, then replay their public C11 hosts offline."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import run
from run import matrix, sdk


ROOT = run.HERE.parent
GROUPS = ("strings", "arrays", "classes", "delegates", "closures", "mixed", "twins", "broken")
CASES = {
    "static_refs": {group: ("StaticRefs.dll", f"{group}--7.txt", f"{group}-31.txt")
                    for group in GROUPS},
    "struct_exec": {"full": ("StructExec.dll", "rows.txt")},
    "array_ops": {"arrays": ("ArrayProbe.dll", "expected.txt")},
    "number_exec": {
        "numbers": ("Numbers.dll", "cases.txt"),
        "finite": ("Finite.dll", "finite.txt", "finite"),
        "invalid": ("Invalid.dll", "invalid"),
        "ledger": ("Numbers.dll", "ledger.txt", "ledger"),
    },
}
ERRORS = (OSError, RuntimeError, KeyError, TypeError, ValueError, subprocess.SubprocessError)


def inputs(args):
    return tuple(name for name in args if name.endswith((".txt", ".dll")))


def read_rows(path, width):
    rows = [line.split() for line in path.read_text(encoding="utf-8").splitlines()]
    sdk.require(rows and all(len(row) == width for row in rows), f"bad oracle rows in {path.name}")
    return rows


def prepare_statics(work, out):
    from static_refs import verify
    sdk.require(verify.GROUPS == GROUPS and verify.SEEDS == (-7, 31), "static traces changed")
    verify.verify(work, argparse.Namespace(native=None, group=None))
    shutil.copyfile(work / "bin/Oracle/release/StaticRefs.dll", out / "StaticRefs.dll")
    result = {}
    for group, (_, first, second) in CASES["static_refs"].items():
        calls = rows = 0
        for name in (first, second):
            shutil.copyfile(work / name, out / name)
            trace = (out / name).read_text(encoding="utf-8").splitlines()
            # Both loads are repeated in the opposite order after context destruction.
            calls += 2 * len(trace)
            rows += 2 * sum(int(line.split()[1]) for line in trace)
        result[group] = [f"replays=4 calls={calls} rows={rows}"]
    return result


def prepare_structs(work, out):
    from struct_exec import verify
    dll, rows, expected = verify.prepare(work, group="full")
    shutil.copyfile(dll, out / "StructExec.dll")
    shutil.copyfile(rows, out / "rows.txt")
    return {"full": [expected]}


def prepare_arrays(work, out):
    from array_ops import verify
    verify.run(work, None)
    shutil.copyfile(work / "reference/bin/Release/net10.0/ArrayProbe.dll", out / "ArrayProbe.dll")
    shutil.copyfile(work / "expected.txt", out / "expected.txt")
    rows = read_rows(out / "expected.txt", 8)
    methods = len({row[0] for row in rows})
    faults = sum(row[5] != "OK" for row in rows)
    return {"arrays": [f"NovaCLR array_ops {methods} wrappers {len(rows)} rows {faults} exceptions"]}


def numeric_output(path):
    rows = read_rows(path, 6)
    methods, good, failed = set(), set(), set()
    faults = 0
    for name, _, _, _, offset, _ in rows:
        methods.add(name)
        if offset == "-1":
            good.add(name)
        else:
            faults += 1
            if name in good:
                failed.add(name)
    return [f"methods={len(methods)} rows={len(rows)} faults={faults} "
            f"batches={len(good)} failed_batches={len(failed)}"]


def ledger_output(path):
    rows = iter(path.read_text(encoding="utf-8").splitlines())
    calls = batches = faults = 0
    for line in rows:
        _, count, failure, _ = line.split()
        calls += 1
        batches += int(count) > 1
        faults += int(failure) >= 0
        for _ in range(int(count)):
            sdk.require(len(next(rows, "").split()) == 3, "truncated ledger")
    # Two loads share a context, then one more load follows its destruction.
    return [f"ledger calls={calls} batches={batches} faults={faults}"] * 3


def prepare_numbers(work, out):
    # Match number_exec/CMakeLists.txt including the generated ckfinite and bad-IL variants.
    for folder, files in (("fixture", ("Numbers.csproj", "Numbers.cs", "Ledger.cs")),
                          ("oracle", ("Oracle.csproj", "Program.cs"))):
        (work / folder).mkdir()
        for file in files:
            shutil.copyfile(ROOT / "number_exec" / file, work / folder / file)
    env = {k: v for k, v in os.environ.items() if k.upper() != "LIB"}
    subprocess.run(["dotnet", "build", "oracle/Oracle.csproj", "-c", "Release",
                    "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "--disable-build-servers",
                    "--nologo", "-v:q"], cwd=work, env=env, check=True, timeout=180)
    binary = work / "oracle/bin/Release/net10.0"
    subprocess.run(["dotnet", binary / "Oracle.dll", out / "cases.txt", out / "Finite.dll",
                    out / "finite.txt", out / "Invalid.dll", out / "ledger.txt"],
                   cwd=work, env=env, check=True, timeout=90)
    shutil.copyfile(binary / "Numbers.dll", out / "Numbers.dll")
    return {"numbers": numeric_output(out / "cases.txt"),
            "finite": numeric_output(out / "finite.txt"), "invalid": [],
            "ledger": ledger_output(out / "ledger.txt")}


def prepare(directory):
    directory = directory.resolve()
    directory.mkdir(parents=True)
    version = subprocess.check_output(["dotnet", "--version"], cwd=directory, text=True,
                                      timeout=30).strip()
    sdk.require(version.startswith("10."), "requires .NET 10 SDK")
    record = {"version": 1, "executor": "Microsoft .NET", "sdk": version,
              "git_head": matrix.revision(), "suites": {}}
    generators = {"static_refs": prepare_statics, "struct_exec": prepare_structs,
                  "array_ops": prepare_arrays, "number_exec": prepare_numbers}
    for suite, generate in generators.items():
        folder = directory / suite
        folder.mkdir()
        with tempfile.TemporaryDirectory(prefix="NCLR-values-oracle-") as temp:
            expected = generate(Path(temp).resolve(), folder)
        files = {file for args in CASES[suite].values() for file in inputs(args)}
        sdk.require(expected.keys() == CASES[suite].keys(), f"incomplete suite {suite}")
        record["suites"][suite] = {
            "inputs": {file: matrix.digest(folder / file) for file in files},
            "consumer_sha256": matrix.digest(ROOT / suite / "consumer.c"),
            "expected": expected,
        }
    data = sdk.encode(record)
    (directory / "fixtures.json").write_bytes(data)
    print(f"TASK-052 prepared {directory} SHA256 {sdk.digest(data)}")


def execute(work, suite, case, args, record, result):
    folder = args.output / suite / case
    folder.mkdir(parents=True)
    isolated = work / case
    isolated.mkdir()
    exe = isolated / "host.exe"
    shutil.copyfile(work / "host.exe", exe)
    result["host_sha256"] = matrix.digest(exe)
    argv = CASES[suite][case]
    result["inputs"] = {}
    for file in inputs(argv):
        dest = isolated / file
        shutil.copyfile(args.fixtures / suite / file, dest)
        result["inputs"][file] = matrix.digest(dest)
        sdk.require(result["inputs"][file] == record["inputs"][file], f"changed fixture {file}")
    raw = folder / "stdout.txt"
    with raw.open("xb") as stdout, (folder / "stderr.txt").open("xb") as stderr:
        process = subprocess.run([exe, *argv], cwd=isolated, env=run.host_environment(),
                                 stdout=stdout, stderr=stderr, timeout=240)
    result["returncode"] = process.returncode
    result["stdout"] = raw.read_text(encoding="utf-8").splitlines()
    sdk.require(process.returncode == 0, f"host exited {process.returncode}, see {suite}/{case}/stderr.txt")
    sdk.require(result["stdout"] == record["expected"][case], "host summary differs from oracle")
    result["accepted"] = True


def replay_suite(args, suite, record, install, result):
    cases = CASES[suite]
    sdk.require(set(record["expected"]) == set(cases), "case list changed")
    sdk.require(set(record["inputs"]) == {f for argv in cases.values() for f in inputs(argv)},
                "input list changed")
    with tempfile.TemporaryDirectory(prefix="NCLR-values-") as temp:
        work = Path(temp).resolve()
        sdk.require(not work.is_relative_to(run.ROOT), "choose TEMP outside the checkout")
        result.update(run.compile_consumer(args, work, ROOT / suite / "consumer.c"))
        copied = result["inputs_sha256"]
        sdk.require(copied["host.c"] == record["consumer_sha256"], "consumer source changed")
        sdk.require(all(copied[key] == value for key, value in install.items()), "installation changed")
        result["cases"] = {}
        for case in cases:
            entry = {"accepted": False}
            result["cases"][case] = entry
            try:
                execute(work, suite, case, args, record, entry)
                print(suite, case, "OK", *entry["stdout"], flush=True)
            except ERRORS as error:
                entry["error"] = str(error)
                print(suite, case, error, file=sys.stderr)
    result["accepted"] = all(entry["accepted"] for entry in result["cases"].values())


def replay(args):
    data = (args.fixtures / "fixtures.json").read_bytes()
    if args.fixtures_sha256 is not None:
        sdk.require(sdk.digest(data) == args.fixtures_sha256.lower(), "fixtures.json digest mismatch")
    record = json.loads(data)
    sdk.require(record["version"] == 1 and record["executor"] == "Microsoft .NET"
                and set(record["suites"]) == set(CASES), "incompatible fixture list")
    prefix = args.install or args.package
    for source in (prefix, args.fixtures):
        sdk.require(not args.output.resolve().is_relative_to(source.resolve()),
                    "keep reports outside the installation and fixtures")
    install = {name: matrix.digest(prefix / name) for name in (sdk.HEADER, sdk.LIB)}
    if args.library_sha256 is not None:
        sdk.require(args.library_sha256.lower() == install[sdk.LIB], "library digest mismatch")
    report = {
        "subject": "NovaCLR installed C ABI v1", "backend": "interpreter",
        "toolchain": sdk.toolchain(), "verifier_git_head": matrix.revision(),
        "fixtures_sha256": sdk.digest(data), "fixture_sdk": record["sdk"],
        "installation_sha256": install, "suites": {},
    }
    args.output.mkdir(parents=True)
    for suite in CASES:
        result = {"accepted": False}
        report["suites"][suite] = result
        try:
            replay_suite(args, suite, record["suites"][suite], install, result)
        except ERRORS as error:
            result["error"] = str(error)
            print(suite, error, file=sys.stderr)
    report["accepted"] = all(result["accepted"] for result in report["suites"].values())
    if any(matrix.digest(prefix / key) != value for key, value in install.items()):
        report.update(accepted=False, error="installation changed during replay")
    raw = sdk.encode(report)
    (args.output / "summary.json").write_bytes(raw)
    print(f"TASK-052 values accepted={report['accepted']} library SHA256 {install[sdk.LIB]}")
    print("summary.json SHA256", sdk.digest(raw))
    return 0 if report["accepted"] else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    build = actions.add_parser("prepare", help="build .NET fixtures and independent references")
    build.add_argument("directory", type=Path, help="new fixture directory")
    check = actions.add_parser("replay", help="link C11 consumers and run without dotnet")
    run.add_source_arguments(check)
    check.add_argument("--fixtures", type=Path, required=True, help="trusted prepare output")
    check.add_argument("--fixtures-sha256", help="previously recorded fixtures.json digest")
    check.add_argument("--library-sha256", help="expected installed novaclr.lib digest")
    args = parser.parse_args()
    try:
        if args.action == "prepare":
            prepare(args.directory)
            return 0
        run.check_source_arguments(parser, args)
        return replay(args)
    except ERRORS as error:
        print(f"TASK-052 values {args.action} failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
