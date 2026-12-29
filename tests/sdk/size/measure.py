"""BM-601 Windows x64 SDK combination sizes. See README.txt for build and replay."""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
from uuid import UUID, uuid4
import zlib

HERE = Path(__file__).resolve().parent
METRICS = HERE.parent / "metrics"
sys.path.insert(0, str(METRICS))
from run import (FLAGS, LINK, SDK_DIR, SYMBOLS, archive, check_archive, check_hash,
                 launch, require, sdk)
import full_sdk

STAGES = ("empty", "vm", "bcl", "app", "aot")
PROFILES = ("bcl", "bcl-aot")
ABI = ("novaclr_abi_version", "novaclr_create", "novaclr_destroy", "novaclr_diagnostic",
       "novaclr_load", "novaclr_resolve", "novaclr_invoke_i32", "novaclr_invoke_i32_batch")
CORELIB = [16033576, "76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9"]
DEFINES = {"empty": [], "vm": ["/DWITH_VM"], "bcl": ["/DNOVACLR_BCL_ONLY=1"],
           "app": [], "aot": ["/DNOVACLR_WITH_AOT=1"]}
INPUTS = {"empty": [], "vm": [], "bcl": [], "app": ["Probe.dll"],
          "aot": ["Probe.dll", "Scalar.dll"]}
OUTPUT = {"empty": [], "vm": [], "bcl": ["NOVACLR CORELIB PASS"],
          "app": ["NOVACLR CORELIB PASS", "NOVACLR BCL PASS"],
          "aot": ["NOVACLR CORELIB PASS", "NOVACLR BCL PASS", "NOVACLR AOT PASS"]}
PLAN = {
    "suite": "sdk-size-v1", "case": "BM-601", "mode": "diagnostic",
    "target": "windows-x64", "backend": "NovaCLR-static", "abi": 1,
    "compile": FLAGS, "link": LINK, "raw": SYMBOLS, "stripped": ["/DEBUG:NONE"],
    "defines": DEFINES, "linked_nonempty": list(ABI), "managed_inputs": INPUTS,
    "external": "System.Private.CoreLib.dll win-x64 10.0.10 (bcl/app/aot only)",
    "transport": "ZIP DEFLATE 9, sorted paths, fixed timestamps, external dependencies excluded",
}
TOOLS = (Path(__file__), METRICS / "host.c", METRICS / "run.py", SDK_DIR / "local_sdk.py",
         SDK_DIR / "full_sdk.py", SDK_DIR / "symbols/archive.py")


def file_record(path):
    data = path.read_bytes()
    return [len(data), sdk.digest(data)]


def package_record(folder, pin, corelib, work):
    # Verify trusted, locally built complete packages before using their inputs.
    work.mkdir()
    full_sdk.verify(folder, pin, corelib, work)
    files = {p.relative_to(folder).as_posix(): p for p in folder.rglob("*") if p.is_file()}
    require(not any(p.name.lower() == "system.private.corelib.dll" for p in files.values()),
            "external CoreLib must not be bundled")
    return {"pin": pin, "sdk": archive(files),
            "manifest": files["manifest.json"].read_bytes().decode("utf-8"),
            "base_manifest": files["base/manifest.json"].read_bytes().decode("utf-8")}


def has_codeview(exe):
    # /DEBUG:NONE can retain a COFF group directory. Only a CodeView
    # record identifies the linked PDB. Inspect both links with the same tool.
    headers = sdk.run(exe.parent, "dumpbin", "/nologo", "/headers", exe)
    require("8664 machine (x64)" in headers, "expected AMD64 PE")
    return bool(re.search(r"\b(?:cv|RSDS|NB10)\b", headers, re.IGNORECASE))


def measure(stage, package, corelib, work):
    from symbols.archive import check_pair

    folder = work / stage
    folder.mkdir()
    extension = stage in ("bcl", "app", "aot")
    source = package / "examples/consumer.c" if extension else METRICS / "host.c"
    shutil.copyfile(source, folder / "host.c")
    sdk.run(folder, "cl", *FLAGS, *DEFINES[stage], "/I", package / "base/include",
            "/I", package / "install/include", "/c", "host.c")
    args = []
    libraries = []
    if stage != "empty":
        libraries = ["/INCLUDE:" + name for name in ABI] + [package / "base/lib/novaclr.lib"]
    if extension:
        libraries.append(package / full_sdk.library("bcl-aot" if stage == "aot" else "bcl"))
        args.append(corelib)
    files = {"host.exe": folder / "host.exe"}
    for name in INPUTS[stage]:
        path = package / ("base/examples/Probe.dll" if name == "Probe.dll" else "examples/Scalar.dll")
        files[name] = folder / name
        shutil.copyfile(path, files[name])
        args.append(name)
    result = {"object": file_record(folder / "host.obj")}
    for mode in ("raw", "stripped"):
        sdk.run(folder, "link", *LINK, *PLAN[mode], "host.obj", *libraries)
        exe = files["host.exe"]
        pdb = folder / "host.pdb"
        require(has_codeview(exe) == (mode == "raw"), "unexpected CodeView record")
        if mode == "raw":
            guid, age = check_pair(exe, pdb)
            result["pair"] = [guid, age]
        else:
            require(not pdb.exists(), "unexpected PDB")
        output = launch(folder, *args)
        require(output == OUTPUT[stage], f"{stage} {mode} self-test failed: {output}")
        inventory = {**files, "host.pdb": pdb} if mode == "raw" else files
        result[mode] = {"stdout": output, "archive": archive(inventory)}
        if mode == "raw":
            pdb.unlink()
    return result


def collect(args, work):
    require(not args.report.exists(), "use a new report path")
    require(re.fullmatch("[A-Za-z0-9_-]{1,40}", args.host), "invalid anonymous label")
    require(not any(os.getenv(name) for name in ("CL", "_CL_", "LINK", "_LINK_")),
            "remove compiler and linker overrides")
    tools = sdk.toolchain()
    folders = {"bcl": args.package.absolute(), "bcl-aot": args.aot.absolute()}
    pins = {"bcl": args.sha256, "bcl-aot": args.aot_sha256}
    corelib = args.corelib.resolve(strict=True)
    require(file_record(corelib) == CORELIB, "wrong external CoreLib")
    packages = {}
    for profile, folder in folders.items():
        require(not args.report.resolve().is_relative_to(folder.resolve()), "keep package read-only")
        print(f"Checking {profile} development package", flush=True)
        packages[profile] = package_record(folder, pins[profile], corelib, work / ("check-" + profile))
        check_package(profile, packages[profile])
    stages = {}
    for stage in STAGES:
        package = folders["bcl-aot" if stage == "aot" else "bcl"]
        print(f"Measuring {stage} pair", flush=True)
        stages[stage] = measure(stage, package, corelib, work)
    require(file_record(corelib) == CORELIB, "external CoreLib changed")
    return {
        "plan": PLAN, "series_id": str(uuid4()), "created_utc": datetime.now(timezone.utc).isoformat(),
        "environment": {"host": args.host, "os": platform.platform(), "cpu": platform.processor(),
                        "python": platform.python_version(), "zlib": zlib.ZLIB_RUNTIME_VERSION,
                        "toolchain": tools},
        "tools": {p.name: sdk.digest(p.read_bytes()) for p in TOOLS},
        "external": CORELIB, "packages": packages, "stages": stages,
    }


def check_package(profile, record):
    require(set(record) == {"pin", "manifest", "base_manifest", "sdk"}, "bad package record")
    full = json.loads(record["manifest"])
    base = json.loads(record["base_manifest"])
    require(full["format"] == 1 and full["profile"] == profile and base["format"] == 3,
            "incorrect SDK format/profile")
    require(full["configuration"] == base["configuration"] == "Release /MD /O2 /Z7",
            "need /Z7 libraries")
    require(full["corelib"] == full_sdk.CORE and base["backend"] == PLAN["backend"],
            "wrong backend/dependency")
    require(set(full["sha256"]) == set(full_sdk.components(profile)) and
            set(base["sha256"]) == set(sdk.FILES), "wrong SDK inventory")
    require(full["host_stdout"].splitlines() == OUTPUT["aot" if profile == "bcl-aot" else "app"],
            "wrong SDK checks")
    for manifest in (full, base):
        require(manifest["target"] == PLAN["target"] and manifest["abi"] == 1 and
                manifest["product_enabled"] is False, "invalid development package")
    require(sdk.digest(record["manifest"].encode()) == record["pin"], "full pin mismatch")
    require(sdk.digest(record["base_manifest"].encode()) == full["base_sha256"], "base pin mismatch")
    hashes = {**full["sha256"], **{"base/"+k: v for k, v in base["sha256"].items()},
              "manifest.json": record["pin"], "base/manifest.json": full["base_sha256"]}
    total = check_archive(record["sdk"], set(hashes))
    for name, digest in hashes.items():
        require(record["sdk"]["files"][name][1] == digest, "package component mismatch")
    return total


def verify(report):
    require(set(report) == {"plan", "series_id", "created_utc", "environment", "tools",
                            "external", "packages", "stages"}, "wrong report fields")
    require(report["plan"] == PLAN and report["external"] == CORELIB, "wrong scope or BCL")
    require(UUID(report["series_id"]).version == 4, "invalid series ID")
    require(datetime.fromisoformat(report["created_utc"]).tzinfo == timezone.utc, "UTC required")
    env = report["environment"]
    require(set(env) == {"host", "os", "cpu", "python", "zlib", "toolchain"} and all(env.values()),
            "missing environment")
    require(set(report["tools"]) == {p.name for p in TOOLS}, "wrong tools")
    for digest in report["tools"].values():
        check_hash(digest)
    packages = report["packages"]
    require(set(packages) == set(PROFILES), "missing SDK")
    lines = [f"BM-601 external CoreLib={CORELIB[0]} bytes (not bundled)"]
    for profile, record in packages.items():
        total = check_package(profile, record)
        lines.append(f"SDK {profile} bytes={total} zip={record['sdk']['zip_bytes']}")
    probe = "base/examples/Probe.dll"
    require(packages["bcl"]["base_manifest"] == packages["bcl-aot"]["base_manifest"],
            "mixed base packages")
    left, right = [json.loads(packages[p]["manifest"]) for p in PROFILES]
    require(left["inputs_sha256"] == right["inputs_sha256"] and
            left["toolchain"] == right["toolchain"] == env["toolchain"] and
            left["sha256"]["examples/consumer.c"] == right["sha256"]["examples/consumer.c"],
            "mixed build inputs")
    require(set(report["stages"]) == set(STAGES), "incomplete measurements")
    previous = None
    seen = set()
    for stage in STAGES:
        package = packages["bcl-aot" if stage == "aot" else "bcl"]["sdk"]["files"]
        sample = report["stages"][stage]
        require(set(sample) == {"raw", "stripped", "object", "pair"}, "wrong stage fields")
        require(type(sample["object"][0]) is int and sample["object"][0] > 0, "missing object")
        check_hash(sample["object"][1])
        guid, age = sample["pair"]
        require(UUID(guid).int != 0 and type(age) is int and age > 0, "invalid PDB pair")
        require(guid not in seen, "duplicate PDB")
        seen.add(guid)
        totals = []
        for mode in ("raw", "stripped"):
            item = sample[mode]
            require(set(item) == {"stdout", "archive"} and item["stdout"] == OUTPUT[stage],
                    f"bad {stage} {mode} self-test")
            files = {"host.exe", *INPUTS[stage]}
            if mode == "raw":
                files.add("host.pdb")
            totals.append(check_archive(item["archive"], files))
            for name in INPUTS[stage]:
                source = probe if name == "Probe.dll" else "examples/Scalar.dll"
                require(item["archive"]["files"][name] == package[source], "wrong managed input")
        require(totals[0] > totals[1], "invalid symbol sizes")
        totals.append(sample["stripped"]["archive"]["zip_bytes"])
        delta = [a-b for a, b in zip(totals, previous or totals)]
        lines.append(f"{stage} raw={totals[0]} stripped={totals[1]} zip={totals[2]} "
                     f"delta(raw,stripped,zip)={delta}")
        previous = totals
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    capture = actions.add_parser("collect")
    capture.add_argument("package", type=Path)
    capture.add_argument("--sha256", required=True)
    capture.add_argument("--aot", type=Path, required=True)
    capture.add_argument("--aot-sha256", required=True)
    capture.add_argument("--corelib", type=Path, required=True)
    capture.add_argument("--host", required=True)
    capture.add_argument("--out", type=Path, required=True, dest="report")
    actions.add_parser("verify").add_argument("report", type=Path)
    args = parser.parse_args()
    if args.action == "verify":
        lines = verify(json.loads(args.report.read_text(encoding="utf-8")))
    else:
        folder = Path(tempfile.mkdtemp(prefix="novaclr-size-"))
        try:
            report = collect(args, folder)
            lines = verify(report)
            with args.report.open("x", encoding="utf-8") as stream:
                json.dump(report, stream, indent=2)
                stream.write("\n")
        except Exception:
            print(f"Retained failed measurement at {folder}", file=sys.stderr)
            raise
        shutil.rmtree(folder)
    print(*lines, sep="\n")


if __name__ == "__main__":
    try:
        main()
    except (KeyError, IndexError, TypeError, ValueError, OSError, RuntimeError, AttributeError,
            subprocess.SubprocessError) as error:
        sys.exit(f"BM-601 rejected: {error}")
