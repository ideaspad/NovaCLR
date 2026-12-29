"""Build and replay trusted, local Windows x64 scalar packages. See TASK-010."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent.parent
LIB = "lib/novaclr.lib"
HEADER = "include/novaclr.h"
SAMPLE = "examples/scalar_consumer.c"
BATCH_SAMPLE = "examples/batch_consumer.c"
PROBE = "examples/Probe.dll"
PROBE_INPUTS = ("Program.cs", "Probe.csproj")
# Pin the reviewed texts independently of the package manifest. Accept Git
# CRLF conversion here only; the manifest still covers the exact file bytes.
NOTICE_HASHES = {
    "LICENSE": "befbbcc99029f246f0b9aef2bb682ef1b5e6182d8ae7937f8184093ad6453351",
    "THIRD_PARTY_NOTICES.txt": "82bc2a292e2b0e9333111b2d88227a988afe9728630ba9eb81ad04646dbf60fb",
}
FILES = (LIB, HEADER, SAMPLE, BATCH_SAMPLE, PROBE, *NOTICE_HASHES, "USAGE.txt", "symbols.txt")
SYMBOLS = ("novaclr_abi_version", "novaclr_create", "novaclr_destroy", "novaclr_diagnostic",
           "novaclr_load", "novaclr_resolve", "novaclr_invoke_i32", "novaclr_invoke_i32_batch")
EXPECTED = "TASK-004 NovaCLR Clamp C01=0,4,10 C02=10 edges=49 seed=0x4e434c52 pairs=256 OK"
BATCH_EXPECTED = "TASK-010 batch consumer OK"
USAGE = """Local scalar smoke only. Windows x64 MSVC Release /MD, C ABI v1.
Use only trusted self-built packages. Keep the build's manifest SHA-256
separately. From an x64 Developer prompt run
python local_sdk.py verify PACKAGE --sha256 TRUSTED_DIGEST
using the matching trusted tool. Add --cpp to repeat both examples as C++17.
See manifest.json for exact versions and imports.
Two C11 consumers exercise eight functions with C01/C02 and batches. Probe.dll is
test input, not the runtime. No general BCL, AOT or DHE support is claimed.
See LICENSE (NovaCLR original code, MIT) and THIRD_PARTY_NOTICES.txt. The host
provides Windows, UCRT and VC runtime libraries. No .NET runtime is bundled.
This local test does not enable a product release. For rollback use the prior
complete package with its matching tool and digest, then restart the host.
Optional /Z7 builds are for private diagnostics. Pair debug files only with
their exact binaries. Never publish the embedded build paths.
"""


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def encode(record):
    return (json.dumps(record, sort_keys=True, indent=2) + "\n").encode("ascii")


def check_notices(folder):
    for name, approved in NOTICE_HASHES.items():
        data = (folder / name).read_bytes()
        require(digest(data.replace(b"\r\n", b"\n")) == approved,
                f"unrecognized notice content: {name}")


def run(cwd, *args, env=None, timeout=240):
    result = subprocess.run(args, cwd=cwd, env=env, timeout=timeout,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        sys.stderr.buffer.write(result.stdout)
        raise RuntimeError(f"{Path(args[0]).name} failed ({result.returncode})")
    return result.stdout.decode("ascii", errors="replace")


def toolchain():
    require(os.name == "nt" and os.getenv("VSCMD_ARG_TGT_ARCH") == "x64",
            "use an x64 MSVC Developer prompt")
    versions = {}
    for key in ("VCToolsVersion", "WindowsSDKVersion"):
        version = os.getenv(key, "").rstrip("\\")
        require(re.fullmatch(r"[0-9.]+", version), f"missing {key}")
        versions[key] = version
    return versions


def check_inventory(package):
    expected = set(FILES) | {"manifest.json", "include", "lib", "examples"}
    pending = [package]
    while pending:
        path = pending.pop()
        info = path.lstat()
        require(not info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT,
                "package contains a reparse point")
        if path != package:
            name = path.relative_to(package).as_posix()
            require(name != "LICENSE-REVIEW.txt", "legacy SDK requires its original tool")
            require(name in expected, f"unexpected component {name}")
            expected.remove(name)
        if stat.S_ISDIR(info.st_mode):
            pending.extend(path.iterdir())
        else:
            require(stat.S_ISREG(info.st_mode) and info.st_nlink == 1, "invalid component")
    require(not expected, f"missing components {sorted(expected)}")


def check_symbols(package, work):
    output = run(work, "dumpbin", "/nologo", "/linkermember:1", package / LIB)
    for name in SYMBOLS:
        require(re.search(rf"\s{re.escape(name)}\s", output), f"missing symbol {name}")


def host_table(work, option, heading):
    # Parse the entire MSVC report to reject delay imports and extra records.
    output = run(work, "dumpbin", "/nologo", option, "host.exe",
                 env=dict(os.environ, VSLANG="1033"))
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    require(lines[:3] == ["Dump of file host.exe", "File Type: EXECUTABLE IMAGE", heading]
            and lines.count("Summary") == 1, f"missing or unexpected dumpbin {option} evidence")
    end = lines.index("Summary")
    require(3 < end < len(lines) - 1 and all(
        re.fullmatch(r"[0-9A-Fa-f]+\s+\.[A-Za-z0-9_$]+", row) for row in lines[end + 1:]),
        f"incomplete dumpbin {option} evidence")
    return lines[3:end]


def check_timezone_imports(work):
    rows = host_table(work, "/imports:advapi32.dll", "Section contains the following imports:")
    fields = ("Import Address Table", "Import Name Table", "time date stamp",
              "Index of first forwarder reference")
    require(len(rows) > 5 and rows[0].lower() == "advapi32.dll" and all(
        re.fullmatch(r"[0-9A-Fa-f]{1,16}\s+" + label, row)
        for row, label in zip(rows[1:5], fields)), "unexpected ADVAPI32 import table")
    allowed = {"EnumDynamicTimeZoneInformation", "GetDynamicTimeZoneInformationEffectiveYears"}
    for row in rows[5:]:
        match = re.fullmatch(r"[0-9A-Fa-f]{1,4}\s+([A-Za-z0-9_]+)", row)
        require(match and match[1] in allowed, f"unreviewed ADVAPI32 import {row}")
        allowed.remove(match[1])


def host_imports(work):
    rows = host_table(work, "/dependents", "Image has the following dependencies:")
    imports = sorted(row.lower() for row in rows)
    require("kernel32.dll" in imports and len(imports) == len(set(imports)),
            "missing or duplicate Windows import evidence")
    for name in imports:
        if name == "advapi32.dll":
            check_timezone_imports(work)
            continue
        allowed = re.fullmatch(r"(kernel32|msvcp140|vcruntime140(_1)?|ucrtbase|"
                               r"api-ms-win-crt-[a-z0-9-]+)\.dll", name)
        require(allowed, f"unreviewed host dependency {name}")
    return imports


def link_host(package, work, sample=SAMPLE, *, cpp=False):
    source = work / ("host.cpp" if cpp else "host.c")
    shutil.copyfile(package / sample, source)
    language = ("/TP", "/std:c++17", "/EHsc") if cpp else ("/TC", "/std:c11")
    # Environment switches such as _CL_=/TC must not override the requested mode.
    env = {key: value for key, value in os.environ.items()
           if key.upper() not in {"CL", "_CL_", "LINK", "_LINK_"}}
    run(work, "cl", "/nologo", *language, "/MD", "/W4", "/WX", "/utf-8",
        "/I", package / "include", source, "/Fehost.exe", "/link", "/machine:x64", package / LIB,
        env=env)
    return host_imports(work)


def replay(package, work, expected=EXPECTED):
    # Run in an empty directory without compiler, checkout or engine paths.
    isolated = work / "run"
    isolated.mkdir()
    system = os.environ["SystemRoot"]
    env = {"SystemRoot": system, "PATH": str(Path(system) / "System32")}
    shutil.copyfile(package / PROBE, isolated / "Probe.dll")
    output = run(isolated, work / "host.exe", "Probe.dll", env=env)
    require(output.splitlines() == [expected], "unexpected C host output")


def exercise_hosts(package, work, record=None, *, cpp=False):
    batch = work / "batch"
    batch.mkdir()
    imports = link_host(package, work, cpp=cpp)
    batch_imports = link_host(package, batch, BATCH_SAMPLE, cpp=cpp)
    if record is not None:
        require(imports == record["imports"], "dependency mismatch")
        require(batch_imports == record["batch_imports"], "batch dependency mismatch")
    replay(package, work)
    replay(package, batch, BATCH_EXPECTED)
    return imports, batch_imports


def manifest(package, version, configuration, revision, inputs, imports, batch_imports, sdk):
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", version), "invalid version")
    require(configuration in ("Release /MD /O1", "Release /MD /O2",
                              "Release /MD /O1 /Z7", "Release /MD /O2 /Z7"),
            "invalid configuration")
    require(re.fullmatch("[a-f0-9]{40}|[a-f0-9]{64}", revision), "invalid base commit")
    require(re.fullmatch("[a-f0-9]{64}", inputs), "invalid source digest")
    require(re.fullmatch(r"10\.\d+\.\d+", sdk), "need .NET SDK 10")
    return {
        "format": 3, "version": version, "target": "windows-x64", "abi": 1,
        "profile": "local-C01-C02", "license": "MIT", "product_enabled": False,
        "backend": "NovaCLR-static", "bcl": None, "aot": None, "dhe": False,
        "fixture_sdk": sdk,
        "base_commit": revision, "inputs_sha256": inputs, "toolchain": toolchain(),
        "configuration": configuration,
        "imports": imports, "host_stdout": EXPECTED,
        "batch_imports": batch_imports, "batch_stdout": BATCH_EXPECTED,
        "sha256": {name: digest((package / name).read_bytes()) for name in FILES},
    }


def validate(package, pin, work):
    toolchain()
    check_inventory(package)
    raw = (package / "manifest.json").read_bytes()
    require(digest(raw) == pin, "manifest digest mismatch")
    record = json.loads(raw)
    require(record["format"] == 3, "unsupported SDK format: use the matching original tool")
    expected = manifest(package, record["version"], record["configuration"],
                        record["base_commit"], record["inputs_sha256"], record["imports"],
                        record["batch_imports"], record["fixture_sdk"])
    require(encode(expected) == raw, "incompatible manifest or component digest mismatch")
    check_notices(package)
    require((package / "symbols.txt").read_text(encoding="utf-8").splitlines() == list(SYMBOLS),
            "symbol list mismatch")
    check_symbols(package, work)
    return record


def verify(package, pin, work, *, cpp=False):
    record = validate(package, pin, work)
    exercise_hosts(package, work, record)
    # Keep verification of older C-only packages available without this option.
    # With it, require the same samples, results and direct imports in C++17.
    if cpp:
        cpp_work = work / "cpp"
        cpp_work.mkdir()
        exercise_hosts(package, cpp_work, record, cpp=True)
    print(f"{record['version']} {EXPECTED}")
    print(f"{record['version']} {BATCH_EXPECTED}")
    if cpp:
        print(f"{record['version']} C++17 {EXPECTED}")
        print(f"{record['version']} C++17 {BATCH_EXPECTED}")


def snapshot(source):
    paths = [ROOT / "CMakeLists.txt", ROOT / "cmake/NovaCLRConfig.cmake",
             ROOT / "docs/contracts/novaclr.h", Path(__file__).resolve()]
    paths.extend(ROOT / "tests/scalar" / Path(name).name for name in (SAMPLE, BATCH_SAMPLE))
    paths.extend(ROOT / name for name in NOTICE_HASHES)
    paths.extend(ROOT / "docs/examples/Probe" / name for name in PROBE_INPUTS)
    paths.extend(path for path in (ROOT / "src").rglob("*")
                 if path.suffix in {".h", ".cpp", ".hpp", ".inc"})
    hashes = {}
    for path in paths:
        relative = path.relative_to(ROOT)
        target = source / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        data = path.read_bytes()
        hashes[relative.as_posix()] = digest(data)
        target.write_bytes(data)
    return digest(encode(hashes))


def build_fixture(package, work):
    inputs = work / "source/docs/examples/Probe"
    sdk = run(inputs, "dotnet", "--version").strip()
    require(sdk.startswith("10."), "need .NET SDK 10")
    # vcvars64 sets Platform=x64. Keep the managed fixture and its output path
    # identical to the reference build regardless of the native host setup.
    run(inputs, "dotnet", "build", "-c", "Release", "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
        "--disable-build-servers", "-v:q")
    shutil.copyfile(inputs / "bin/Release/net10.0/Probe.dll", package / PROBE)
    return sdk


def install(package, flags, work):
    source = work / "source"
    inputs = snapshot(source)
    check_notices(source)
    run(work, "cmake", "-S", source, "-B", "build", "-G", "Ninja",
        "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=cl",
        "-DCMAKE_CXX_COMPILER=cl", f"-DCMAKE_CXX_FLAGS_RELEASE={flags} /DNDEBUG")
    # Allow the same cold native build window as tests/host/verify_install.py.
    run(work, "cmake", "--build", "build", "--target", "novaclr", "--parallel", "3", timeout=900)
    run(work, "cmake", "--install", "build", "--prefix", package, "--component", "NovaCLRBase")
    for name in NOTICE_HASHES:
        shutil.copyfile(source / name, package / name)
    (package / SAMPLE).parent.mkdir()
    for name in (SAMPLE, BATCH_SAMPLE):
        shutil.copyfile(source / "tests/scalar" / Path(name).name, package / name)
    return inputs, build_fixture(package, work)


def build(destination, version, optimization, work, debug_symbols=False):
    toolchain()
    require(not destination.exists(), "destination already exists")
    require(not destination.resolve().is_relative_to(ROOT), "choose output outside checkout")
    revision = run(ROOT, "git", "rev-parse", "HEAD").strip()
    package = work / "candidate"
    flags = "/" + optimization + (" /Z7" if debug_symbols else "")
    # Remove the fixture build, private headers and objects before linking the host.
    with tempfile.TemporaryDirectory(dir=work) as scratch:
        inputs, sdk = install(package, flags, Path(scratch))
    check_notices(package)
    (package / "USAGE.txt").write_text(USAGE, encoding="utf-8")
    (package / "symbols.txt").write_text("\n".join(SYMBOLS) + "\n", encoding="utf-8")
    check_symbols(package, work)
    imports, batch_imports = exercise_hosts(package, work)
    raw = encode(manifest(package, version, "Release /MD " + flags, revision, inputs,
                          imports, batch_imports, sdk))
    (package / "manifest.json").write_bytes(raw)
    check_inventory(package)
    package.rename(destination)
    print(f"{version} {EXPECTED}")
    print(f"{version} {BATCH_EXPECTED}")
    print(f"manifest SHA256 {digest(raw)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    create = actions.add_parser("build")
    create.add_argument("package", type=Path)
    create.add_argument("--version", required=True)
    create.add_argument("--optimization", choices=("O1", "O2"), default="O2")
    create.add_argument("--debug-symbols", action="store_true",
                        help="embed /Z7 debug information in a separate private library")
    check = actions.add_parser("verify")
    check.add_argument("package", type=Path)
    check.add_argument("--sha256", required=True)
    check.add_argument("--cpp", action="store_true",
                       help="also compile and run both packaged C11 examples as C++17")
    args = parser.parse_args()
    package = args.package.absolute()
    try:
        parent = package.parent if args.action == "build" else Path(tempfile.gettempdir())
        if args.action == "build":
            require(not parent.resolve().is_relative_to(ROOT), "choose workspace outside checkout")
        with tempfile.TemporaryDirectory(prefix="NovaCLR sdk ", dir=parent) as tmp:
            if args.action == "build":
                build(package, args.version, args.optimization, Path(tmp), args.debug_symbols)
            else:
                verify(package, args.sha256, Path(tmp), cpp=args.cpp)
    except (OSError, RuntimeError, ValueError, TypeError, KeyError, AttributeError,
            subprocess.SubprocessError) as error:
        print(f"SDK rejected: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
