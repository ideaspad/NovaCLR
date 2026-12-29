"""TASK-010 Windows x64 file-open diagnostic for trusted self-built format 3 packages."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/sdk"))
import local_sdk as sdk


def audit_host(package, work, sample, imports, expected_output):
    sdk.require(sdk.link_host(package, work, sample) == imports, "dependency mismatch")
    shutil.copyfile(HERE / "file_audit.cpp", work / "file_audit.cpp")
    sdk.run(work, "cl", "/nologo", "/W4", "/WX", "/utf-8", "/MD", "/std:c11", "/TC",
            "/Dmain=scalar_consumer_main", "/I", package / "include", "/c", "host.c")
    sdk.run(work, "cl", "/nologo", "/W4", "/WX", "/utf-8", "/MD", "/std:c++17",
            "/EHsc", "file_audit.cpp", "host.obj", package / sdk.LIB, "/Feaudit.exe")
    system = os.environ["SystemRoot"]
    env = {"SystemRoot": system, "PATH": str(Path(system) / "System32")}
    for mode, argument, expected in [
        ("negative", ROOT / "docs/contracts/novaclr.h", 3),
        ("positive", "clean", 0),
    ]:
        isolated = work / mode
        isolated.mkdir()
        shutil.copyfile(package / sdk.PROBE, isolated / "Probe.dll")
        result = subprocess.run([work / "audit.exe", argument], cwd=isolated, env=env,
                                capture_output=True, timeout=60)
        lines = result.stdout.decode("ascii", errors="replace").splitlines()
        print(sample, mode, f"exit={result.returncode}", *lines, flush=True)
        sdk.require(result.returncode == expected and len(lines) == 2 and
                    lines[0] == expected_output and lines[1].startswith("audit events="),
                    f"{mode} audit incomplete or unexpected access")


def audit(package, pin, work):
    record = sdk.validate(package, pin, work)
    for sample, field, expected in [
        (sdk.SAMPLE, "imports", sdk.EXPECTED),
        (sdk.BATCH_SAMPLE, "batch_imports", sdk.BATCH_EXPECTED),
    ]:
        folder = work / Path(sample).stem
        folder.mkdir()
        audit_host(package, folder, sample, record[field], expected)
    print(f"TASK-010 {record['version']} scalar and batch thread file audit OK "
          f"(format={record['format']} license={record['license']} "
          f"product_enabled={record['product_enabled']})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--sha256", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="NovaCLR audit ") as temp:
        work = Path(temp).resolve()
        sdk.require(not work.is_relative_to(ROOT), "choose TEMP outside checkout")
        audit(args.package.absolute(), args.sha256, work)


if __name__ == "__main__":
    main()
