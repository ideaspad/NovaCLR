"""Prepare .NET references once and replay three C11 clients against an installed SDK."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import run
from run import matrix, sdk


SUITES = {
    "statics": ("fixture.dll", "direct.txt", "forward.txt"),
    "dynamic_strings": ("fixture.dll", "rows.txt", "System.Runtime.dll", "System.Private.CoreLib.dll"),
    "typed_handlers": ("fixture.dll", "fault.dll"),
}
ERRORS = (OSError, RuntimeError, KeyError, ValueError, TypeError, subprocess.SubprocessError)


def generate(name, work):
    # Import build helpers only on the machine preparing the managed inputs.
    if name == "statics":
        from statics import verify
        dll, direct, forward, expected = verify.prepare(work)
        return (dll, direct, forward), [expected]
    if name == "dynamic_strings":
        from dynamic_strings import verify
        dll, rows = verify.prepare(work)
        lines = [line.split() for line in rows.read_text(encoding="utf-8").splitlines()]
        sdk.require(lines and all(len(row) == 7 for row in lines), "invalid string rows")
        failures = sum(row[4] != "OK" for row in lines)
        expected = (f"TASK-032 dynamic strings OK rows={len(lines)} "
                    f"exceptions={failures} batches={len(lines)}")
        return (dll, rows, *verify.framework()), [expected]
    if name == "typed_handlers":
        from typed_handlers import verify
        dll, expected = verify.build(work)
        return (dll, work / "fault.dll"), expected
    raise ValueError(f"unknown fixture {name}")


def consumer(name):
    return run.HERE.parent / name / "consumer.c"


def prepare(directory):
    directory = directory.resolve()
    directory.mkdir(parents=True)
    record = {"version": 1, "executor": "Microsoft .NET", "git_head": matrix.revision(),
              "suites": {}}
    for name, files in SUITES.items():
        folder = directory / name
        folder.mkdir()
        with tempfile.TemporaryDirectory(prefix="NCLR-oracle-") as temp:
            work = Path(temp).resolve()
            paths, expected = generate(name, work)
            for source, target in zip(paths, files, strict=True):
                shutil.copyfile(source, folder / target)
        sdk.require(expected and all(expected), f"{name}: empty expected output")
        record["suites"][name] = {
            "inputs": {file: matrix.digest(folder / file) for file in files},
            "consumer_sha256": matrix.digest(consumer(name)), "expected": expected,
        }
    data = sdk.encode(record)
    (directory / "fixtures.json").write_bytes(data)
    print(f"TASK-052 prepared {directory} SHA256 {sdk.digest(data)}")


def replay_one(args, name, reference, report):
    folder = args.output / name
    folder.mkdir()
    files = SUITES[name]
    with tempfile.TemporaryDirectory(prefix="NCLR-sdk-") as temp:
        work = Path(temp).resolve()
        sdk.require(not work.is_relative_to(run.ROOT), "choose TEMP outside the checkout")
        isolated = work / "run"
        isolated.mkdir()
        for file in files:
            shutil.copyfile(args.fixtures / name / file, isolated / file)
        report["fixture_sha256"] = {f: matrix.digest(isolated / f) for f in files}
        sdk.require(report["fixture_sha256"] == reference["inputs"], "fixture changed")
        report.update(run.compile_consumer(args, work, consumer(name)))
        sdk.require(report["inputs_sha256"]["host.c"] == reference["consumer_sha256"],
                    "consumer changed since preparation")
        exe = isolated / "host.exe"
        shutil.copyfile(work / "host.exe", exe)
        report["host_sha256"] = matrix.digest(exe)
        raw = folder / "stdout.txt"
        with raw.open("xb") as stdout, (folder / "stderr.txt").open("xb") as stderr:
            process = subprocess.run([exe, *files], cwd=isolated, env=run.host_environment(),
                                     stdout=stdout, stderr=stderr, timeout=120)
        report["returncode"] = process.returncode
        sdk.require(process.returncode == 0, f"host exit {process.returncode}, see {name}/stderr.txt")
    lines = raw.read_text(encoding="utf-8").splitlines()
    sdk.require(lines == reference["expected"], f"stdout does not match {name} reference")
    report["accepted"] = True


def replay(args):
    raw = (args.fixtures / "fixtures.json").read_bytes()
    if args.fixtures_sha256 is not None:
        sdk.require(sdk.digest(raw) == args.fixtures_sha256.lower(), "fixtures.json digest mismatch")
    record = json.loads(raw)
    sdk.require(record["version"] == 1 and record["executor"] == "Microsoft .NET"
                and isinstance(record["suites"], dict)
                and record["suites"].keys() == SUITES.keys(), "incomplete fixture set")
    report = {
        "subject": "NovaCLR installed C ABI v1", "backend": "interpreter",
        "toolchain": sdk.toolchain(), "verifier_git_head": matrix.revision(),
        "fixtures_sha256": sdk.digest(raw), "suites": {},
    }
    args.output.mkdir(parents=True)
    for name in SUITES:
        result = {"accepted": False}
        report["suites"][name] = result
        try:
            replay_one(args, name, record["suites"][name], result)
        except ERRORS as error:
            result["error"] = str(error)
            print(f"{name}: {error}", file=sys.stderr)
        print(f"TASK-052 {name} accepted={result['accepted']}")
    results = report["suites"].values()
    installs = {(row["inputs_sha256"][sdk.HEADER], row["inputs_sha256"][sdk.LIB])
                for row in results if "inputs_sha256" in row}
    report["accepted"] = all(row["accepted"] for row in results) and len(installs) == 1
    if len(installs) > 1:
        report["error"] = "installation changed between clients"
        print(report["error"], file=sys.stderr)
    (args.output / "summary.json").write_bytes(sdk.encode(report))
    return 0 if report["accepted"] else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    build = actions.add_parser("prepare", help="generate local trusted .NET fixtures")
    build.add_argument("directory", type=Path, help="new fixture directory")
    check = actions.add_parser("replay", help="compile consumers and replay offline")
    check.add_argument("--fixtures", type=Path, required=True, help="trusted prepare output")
    check.add_argument("--fixtures-sha256", help="previously recorded fixtures.json digest")
    run.add_source_arguments(check)
    args = parser.parse_args()
    try:
        if args.action == "prepare":
            prepare(args.directory)
            return 0
        run.check_source_arguments(parser, args)
        return replay(args)
    except ERRORS as error:
        print(f"TASK-052 {args.action} failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
