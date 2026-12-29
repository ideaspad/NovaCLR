"""Replay pinned C# 1–7.2 cases with two independently linked Windows SDK clients."""

import argparse
from pathlib import Path
import shutil
import subprocess
from types import SimpleNamespace

import run
from early_wasm import collect
from run import matrix, sdk


CLIENT = run.HERE.parent / "priority/consumer.c"


def check_inputs(work, files):
    for name, expected in files.items():
        sdk.require(matrix.digest(work / name) == expected, f"{work}: changed {name}")


def replay(host, host_pin, early, inputs, cases, out):
    outputs = {}
    for folder, names in cases:
        work = out / folder
        work.mkdir(parents=True)
        files = {"host.exe": host_pin}
        for filename in ("Earlier.dll", "early.tsv"):
            files[filename] = inputs[(folder / filename).as_posix()]
            shutil.copyfile(early / folder / filename, work / filename)
        exe = work / "host.exe"
        shutil.copyfile(host, exe)
        check_inputs(work, files)
        result = subprocess.run([exe, "Earlier.dll", "early.tsv"], cwd=work,
                                env=run.host_environment(), capture_output=True, timeout=120)
        (work / "stdout.txt").write_bytes(result.stdout)
        (work / "stderr.txt").write_bytes(result.stderr)
        check_inputs(work, files)
        expected = [f"PASS Earlier::{name} 5" for name in names]
        expected.append(f"NovaCLR priority methods={len(names)} rows={len(names)*5} exceptions=0")
        sdk.require(result.returncode == 0 and not result.stderr and
                    result.stdout.decode("utf-8").splitlines() == expected,
                    f"{work}: unexpected host result, see stdout.txt and stderr.txt")
        outputs[folder.as_posix()] = matrix.digest(work / "stdout.txt")
    return outputs


def verify(early, early_pin, install, lib_pin, package, package_pin, out):
    for source in (run.ROOT, early, install, package):
        sdk.require(not out.is_relative_to(source), f"output must be outside {source}")
    inputs, cases = collect(early, early_pin)
    rows = sum(5 * len(names) for _, names in cases)
    sdk.require(len(cases) == 18 and rows == 450, "unexpected language matrix")
    sdk.require(matrix.digest(install / sdk.LIB) == lib_pin, "different installed library")
    header = matrix.digest(run.ROOT / "docs/contracts/novaclr.h")
    client = matrix.digest(CLIENT)
    report = {"subject": "NovaCLR installed C ABI v1", "backend": "interpreter",
              "toolchain": sdk.toolchain(), "early_summary_sha256": early_pin,
              "driver_sha256": matrix.digest(Path(__file__)), "assemblies": len(cases),
              "rows_per_host": rows, "inputs": inputs, "hosts": {}}
    out.mkdir(parents=True)
    for label, pin in (("install", None), ("package", package_pin)):
        work = out / label
        work.mkdir()
        args = SimpleNamespace(install=install if label == "install" else None,
                               package=package if label == "package" else None, sha256=pin)
        host = run.compile_consumer(args, work, CLIENT)
        source = host["inputs_sha256"]
        sdk.require(source["host.c"] == client and source[sdk.HEADER] == header,
                    f"{label}: unexpected client or ABI header")
        if label == "install":
            sdk.require(source[sdk.LIB] == lib_pin, "installation changed while linking")
        exe = work / "host.exe"
        host["host_sha256"] = matrix.digest(exe)
        host["outputs"] = replay(exe, host["host_sha256"], early, inputs, cases, work)
        sdk.require(matrix.digest(exe) == host["host_sha256"], f"{label}: host changed")
        report["hosts"][label] = host
        print(f"{label} matched {len(cases)} assemblies, {rows} rows", flush=True)

    for label, prefix in (("install", install), ("package", package)):
        source = report["hosts"][label]["inputs_sha256"]
        for name in (sdk.HEADER, sdk.LIB):
            sdk.require(matrix.digest(prefix / name) == source[name], f"{label}: changed {name}")
    sdk.require(matrix.digest(package / "manifest.json") == package_pin, "package changed")
    sdk.require(matrix.digest(CLIENT) == client and collect(early, early_pin) == (inputs, cases),
                "reference or client changed")
    sdk.require(report["hosts"]["install"]["outputs"] == report["hosts"]["package"]["outputs"],
                "different host outputs")
    report["accepted"] = True
    (out / "summary.json").write_bytes(sdk.encode(report))
    print("summary.json SHA256", matrix.digest(out / "summary.json"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("early", "install", "package", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    for name in ("early-sha256", "library-sha256", "sha256"):
        parser.add_argument("--" + name, required=True)
    options = parser.parse_args()
    verify(options.early.resolve(), options.early_sha256.lower(), options.install.resolve(),
           options.library_sha256.lower(), options.package.resolve(), options.sha256.lower(),
           options.output.resolve())
