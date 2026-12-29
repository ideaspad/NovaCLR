"""Run public C11 differential suites against one Windows x64 SDK, with live .NET oracles."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile

import run
from run import matrix, sdk


ROOT = run.HERE.parent
SUITES = {name: (name + "/consumer.c", ()) for name in (
    "module_init", "instances", "boxing", "span_slice", "typed_strings", "volatile_exec",
    "block_exec", "calli_exec", "sizeof_exec", "typedref_exec", "vectors", "integer",
    "calendar_exec", "intrinsics", "linq_exec", "generic_exec", "tail_exec",
    "struct_array_exec", "generic_owner_exec", "fnptr_local", "generic_static_exec",
)}
SUITES["boxed_dispatch"] = ("struct_exec/consumer.c", ())
SUITES["interfaces"] = ("interfaces/constrained_test.c", ("--constrained",))
ERRORS = (OSError, RuntimeError, KeyError, TypeError, ValueError, subprocess.SubprocessError)


def check(args, name, install):
    source, options = SUITES[name]
    driver = ROOT / name / "verify.py"
    result = {"accepted": False, "driver_sha256": matrix.digest(driver), "options": options}
    log = args.output / (name + ".log")
    try:
        with tempfile.TemporaryDirectory(prefix="NCLR-suite-") as temp:
            work = Path(temp).resolve()
            sdk.require(not work.is_relative_to(run.ROOT), "choose TEMP outside the checkout")
            result.update(run.compile_consumer(args, work, ROOT / source))
            sdk.require(all(result["inputs_sha256"][k] == v for k, v in install.items()),
                        "installation changed during compilation")
            exe = work / "host.exe"
            result["host_sha256"] = matrix.digest(exe)
            with log.open("xb") as stream:
                process = subprocess.run([sys.executable, "-B", driver, *options, "--native", exe],
                                         cwd=work, stdout=stream, stderr=subprocess.STDOUT,
                                         timeout=480)
            result["returncode"] = process.returncode
            result["log_sha256"] = matrix.digest(log)
            sdk.require(process.returncode == 0, f"driver exited {process.returncode}, see {log.name}")
            result["accepted"] = True
    except ERRORS as error:
        result["error"] = str(error)
    print(name, result.get("error", "passed"), flush=True)
    return name, result


def verify(args):
    prefix = args.install or args.package
    sdk.require(not args.output.resolve().is_relative_to(prefix.resolve()),
                "keep results outside the installation")
    args.output.mkdir(parents=True)
    install = {k: matrix.digest(prefix / k) for k in (sdk.HEADER, sdk.LIB)}
    report = {"subject": "NovaCLR installed C ABI v1", "backend": "interpreter",
              "reference": "live Microsoft .NET 10", "toolchain": sdk.toolchain(),
              "verifier_git_head": matrix.revision(), "installation_sha256": install}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        suites = dict(pool.map(lambda name: check(args, name, install), SUITES))
    report["suites"] = suites
    report["accepted"] = all(entry["accepted"] for entry in suites.values())
    if any(matrix.digest(prefix / key) != value for key, value in install.items()):
        report.update(accepted=False, error="installation changed during verification")
    (args.output / "summary.json").write_bytes(sdk.encode(report))
    return 0 if report["accepted"] else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    run.add_source_arguments(parser)
    parser.add_argument("--jobs", type=int, default=1, choices=range(1, 9))
    args = parser.parse_args()
    run.check_source_arguments(parser, args)
    try:
        return verify(args)
    except ERRORS as error:
        print(f"TASK-052 SDK suites failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
