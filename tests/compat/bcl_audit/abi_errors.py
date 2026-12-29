"""Recheck cross-module exception diagnostics with both installed C ABI v1 clients.

Run after phase3.py. Pass its exception/ subdirectory as --exception.
Use an MSVC x64 Developer PowerShell and an independently recorded SDK manifest digest.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from typed_sdk.run import compile_consumer, host_environment
from migration import require
from scalar_cases import framework


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inputs(cases, runtime):
    recorded = {}
    for line in (cases / "inputs.sha256").read_text(encoding="utf-8").splitlines():
        sha, name = line.split("  ", 1)
        require(name not in recorded, f"duplicate fixture {name}")
        recorded[name] = sha
    projects = [cases / name.lower() / "bin/Release/net10.0" / (name + ".dll")
                for name in ("Middle", "Tail", "Caller")]
    images = [*projects[:2], *framework(runtime), projects[2]]
    for image in images:
        require(digest(image) == recorded.get(image.name), f"fixture mismatch {image.name}")
    return images


def observe(exe, images, dest):
    dest.mkdir()
    shutil.copyfile(exe, dest / "host.exe")
    for image in images:
        shutil.copyfile(image, dest / image.name)
        require(digest(dest / image.name) == digest(image), f"copy mismatch {image.name}")
    result = subprocess.run([dest / "host.exe", *(image.name for image in images)], cwd=dest,
                            env=host_environment(), capture_output=True, timeout=120)
    (dest / "observations.log").write_bytes(result.stdout)
    (dest / "stderr.log").write_bytes(result.stderr)
    lines = result.stdout.splitlines()
    require(result.returncode == 0 and not result.stderr and len(lines) == 7 and
            lines[-1] == b"PASS checks=179", f"diagnostic test failed, see {dest}")
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("install", "package", "exception", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="independently recorded manifest digest")
    args = parser.parse_args()
    images = inputs(args.exception.resolve(), args.runtime.resolve())
    out = args.out.resolve()
    out.mkdir(parents=True)
    outputs = []
    evidence = {}
    for label in ("install", "package"):
        work = out / label
        work.mkdir()
        opts = argparse.Namespace(install=args.install.resolve() if label == "install" else None,
                                  package=args.package.resolve() if label == "package" else None,
                                  sha256=args.sha256 if label == "package" else None)
        record = compile_consumer(opts, work, HERE / "abi_errors.c")
        outputs.append(observe(work / "host.exe", images, work / "run"))
        record["host_sha256"] = digest(work / "host.exe")
        evidence[label] = record
    require(outputs[0] == outputs[1], "installed and unpacked results differ")
    (out / "observations.log").write_bytes(outputs[0])
    evidence.update({"images": {p.name: digest(p) for p in images}, "checks_per_client": 179,
                     "observations_sha256": digest(out / "observations.log")})
    (out / "summary.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8")
    print("PASS 179 assertions per C11 client, both logs identical")


if __name__ == "__main__":
    main()
