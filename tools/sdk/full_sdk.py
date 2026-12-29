"""Build or replay trusted Windows x64 development packages. See tests/sdk/full."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile

import local_sdk as base
from local_sdk import digest, encode, require, run


ROOT = base.ROOT
PROFILES = ("bcl", "bcl-aot")
CORE = {
    "version": "10.0.10", "target": "win-x64", "bundled": False,
    "file": "System.Private.CoreLib.dll", "size": 16_033_576,
    "sha256": "76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9",
}
HEADER = "install/include/novaclr_extensions.h"
SAMPLE = "examples/consumer.c"
SCALAR = "examples/Scalar.dll"
HEADERS = {
    "base/" + base.HEADER: "6e312ad1ec192be7ea52dba1bba02ffa6503c411a03657c31eda9319b7b286a2",
    HEADER: "146cb371f2bff8f3e5d0536bd24364e8880d97e75b8f881339fb92e399fc683a",
}
SYMBOLS = ["novaclr_activate_corelib_v1", "novaclr_invoke_object_i32_v1",
           "novaclr_invoke_aot_i32_v1"]
USAGE = """Local Windows x64 development only. Link base/lib/novaclr.lib and
the single library in install/lib. Use both include directories. For the AOT
profile compile examples/consumer.c with NOVACLR_WITH_AOT=1. See manifest.json.
Use matching trusted tools outside this package. Keep the manifest pin separately.
python -B full_sdk.py verify PACKAGE --sha256 TRUSTED_PIN --corelib EXTERNAL_FILE
Only NovaCLR original code is covered by base/LICENSE. See base/THIRD_PARTY_NOTICES.txt.
Supply the separately licensed win-x64 .NET 10.0.10 CoreLib locally. It is not
included. No product release. Roll back by restarting with the prior complete
package, trusted tools, matching external implementation and prior pin.
"""


def library(profile):
    require(profile in PROFILES, "unsupported profile")
    return "install/lib/novaclr_" + profile.replace("-", "_") + ".lib"


def components(profile):
    files = [HEADER, SAMPLE, library(profile), "USAGE.txt"]
    return files + ([SCALAR] if profile == "bcl-aot" else [])


def check_core(core):
    require(core.is_file() and core.stat().st_size == CORE["size"]
            and digest(core.read_bytes()) == CORE["sha256"], "external CoreLib mismatch")


def check_tree(package, profile):
    # The base subtree has its own independent format and strict inventory.
    files = set(components(profile)) | {"manifest.json"}
    dirs = {"base", "install", "install/include", "install/lib", "examples"}
    pending = [package]
    while pending:
        path = pending.pop()
        info = path.lstat()
        require(not info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT,
                "reparse point in package")
        name = path.relative_to(package).as_posix()
        if stat.S_ISDIR(info.st_mode):
            if path != package:
                require(name in dirs, f"unexpected directory {name}")
                dirs.remove(name)
            if name != "base":
                pending.extend(path.iterdir())
        else:
            require(name in files and stat.S_ISREG(info.st_mode) and info.st_nlink == 1,
                    f"unexpected file {name}")
            files.remove(name)
    require(not (dirs or files), f"missing package components {sorted(dirs | files)}")


def manifest(package, profile, version, base_record, sources, imports):
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", version), "invalid version")
    require(re.fullmatch(r"[0-9a-f]{64}", sources), "invalid input digest")
    for name, pin in HEADERS.items():
        require(digest((package / name).read_bytes().replace(b"\r\n", b"\n")) == pin,
                f"unrecognized ABI header {name}")
    require((package / "USAGE.txt").read_bytes() == USAGE.encode("ascii"), "invalid usage notice")
    aot = profile == "bcl-aot"
    symbols = SYMBOLS if aot else SYMBOLS[:2]
    signature = {"abi": 1, "headers": HEADERS, "base": base.SYMBOLS, "extensions": symbols}
    return {
        "format": 1, "profile": profile, "version": version, "target": "windows-x64",
        "abi": 1, "product_enabled": False, "dhe": False, "corelib": CORE,
        "base_sha256": digest((package / "base/manifest.json").read_bytes()),
        "base_commit": base_record["base_commit"], "configuration": base_record["configuration"],
        "toolchain": base.toolchain(), "inputs_sha256": sources, "imports": imports,
        "symbols": symbols, "signature_sha256": digest(encode(signature)),
        "host_stdout": "NOVACLR CORELIB PASS\nNOVACLR BCL PASS" + ("\nNOVACLR AOT PASS" if aot else ""),
        "sha256": {name: digest((package / name).read_bytes()) for name in components(profile)},
    }


def link(package, profile, work, *, cpp=False):
    lib = package / library(profile)
    output = run(work, "dumpbin", "/nologo", "/linkermember:1", lib)
    expected = SYMBOLS if profile == "bcl-aot" else SYMBOLS[:2]
    actual = set(re.findall(r"\s(novaclr_[A-Za-z0-9_]+)\s", output))
    require(actual == set(expected), "extension symbol mismatch")
    source = "host.cpp" if cpp else "host.c"
    shutil.copyfile(package / SAMPLE, work / source)
    language = ("/TP", "/std:c++17", "/EHsc") if cpp else ("/TC", "/std:c11")
    flags = ["/DNOVACLR_WITH_AOT=1"] if profile == "bcl-aot" else []
    env = {key: value for key, value in os.environ.items()
           if key.upper() not in {"CL", "_CL_", "LINK", "_LINK_"}}
    run(work, "cl", "/nologo", *language, "/MD", "/O2", "/utf-8", "/W4", "/WX",
        *flags, "/I", package / "base/include", "/I", package / "install/include",
        source, "/Fehost.exe", "/link", "/machine:x64", lib, package / "base" / base.LIB, env=env)
    return base.host_imports(work)


def replay(package, record, core, work):
    # Runtime lookup has no access to developer PATH entries. CoreLib is read
    # explicitly as data by the external host. No runtime is redistributed.
    isolated = work / "run"
    isolated.mkdir()
    shutil.copyfile(package / "base" / base.PROBE, isolated / "Probe.dll")
    args = [core, "Probe.dll"]
    if record["profile"] == "bcl-aot":
        shutil.copyfile(package / SCALAR, isolated / "Scalar.dll")
        args.append("Scalar.dll")
    system = os.environ["SystemRoot"]
    env = {"SystemRoot": system, "PATH": str(Path(system) / "System32")}
    output = run(isolated, work / "host.exe", *args, env=env)
    require(output.splitlines() == record["host_stdout"].splitlines(), "extension output mismatch")


def verify(package, pin, core, work, *, cpp=False):
    check_core(core)
    raw = (package / "manifest.json").read_bytes()
    require(digest(raw) == pin, "manifest digest mismatch")
    record = json.loads(raw)
    profile = record["profile"]
    check_tree(package, profile)
    original = package / "base"
    inner = work / "scalar"
    inner.mkdir()
    basic = base.validate(original, record["base_sha256"], inner)
    require(record["version"] == basic["version"], "base version mismatch")
    wanted = manifest(package, profile, record["version"], basic,
                      record["inputs_sha256"], record["imports"])
    require(encode(wanted) == raw, "incompatible manifest or component digest mismatch")
    require(link(package, profile, work) == record["imports"], "dependency mismatch")
    base.exercise_hosts(original, inner, basic)
    replay(package, record, core, work)
    if cpp:
        other = work / "cpp"
        other_base = other / "scalar"
        other_base.mkdir(parents=True)
        require(link(package, profile, other, cpp=True) == record["imports"],
                "C++17 dependency mismatch")
        base.exercise_hosts(original, other_base, basic, cpp=True)
        replay(package, record, core, other)
    # A failed second language must not produce an overall pass marker.
    print(record["host_stdout"], flush=True)
    if cpp:
        for line in record["host_stdout"].splitlines():
            print(f"C++17 {line}", flush=True)
    print(f"{record['version']} {profile} verified")


def compile_all(work, debug_symbols):
    # The two profiles use a single compilation of the base archive, even if
    # this checkout is changing during the subsequent build.
    source = work / "source"
    inputs = base.snapshot(source)
    base.check_notices(source)
    extra = {}
    for folder in ("docs/examples", "tests", "tools/aot", "tools/sdk/extensions"):
        for path in (ROOT / folder).rglob("*"):
            if path.suffix not in {".c", ".cpp", ".h", ".cs", ".csproj", ".cmake"} and path.name != "CMakeLists.txt":
                continue
            name = path.relative_to(ROOT)
            target = source / name
            if target.exists() or set(name.parts) & {"bin", "obj"}:
                continue
            data = path.read_bytes()
            extra[name.as_posix()] = digest(data)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
    flags = "/O2" + (" /Z7" if debug_symbols else "")
    print("Configuring isolated Windows x64 source snapshot", flush=True)
    run(work, "cmake", "-S", source, "-B", "build", "-G", "Ninja",
        "-DBUILD_TESTING=ON", "-DNOVACLR_CORELIB_TESTS=ON", "-DNOVACLR_AOT_TESTS=ON",
        "-DNOVACLR_SDK_EXTENSIONS=ON", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl",
        f"-DCMAKE_CXX_FLAGS_RELEASE={flags} /DNDEBUG")
    subprocess.run(["cmake", "--build", "build", "--parallel", "3", "--target",
                    "novaclr", "novaclr_bcl", "novaclr_bcl_aot"],
                   cwd=work, check=True, timeout=1200)
    run(work, "cmake", "--install", "build", "--prefix", work / "install")
    extra["base_inputs"] = inputs
    extra["tools/sdk/full_sdk.py"] = digest(Path(__file__).read_bytes())
    return inputs, digest(encode(extra)), "Release /MD " + flags


def create_base(work, version, inputs, configuration):
    package = work / "base"
    source = work / "source"
    revision = run(ROOT, "git", "rev-parse", "HEAD").strip()
    for name in (base.LIB, base.HEADER):
        (package / name).parent.mkdir(parents=True)
        shutil.copyfile(work / "install" / name, package / name)
    for name in base.NOTICE_HASHES:
        shutil.copyfile(source / name, package / name)
    (package / "examples").mkdir()
    for name in (base.SAMPLE, base.BATCH_SAMPLE):
        shutil.copyfile(source / "tests/scalar" / Path(name).name, package / name)
    sdk = base.build_fixture(package, work)
    (package / "USAGE.txt").write_text(base.USAGE, encoding="utf-8")
    (package / "symbols.txt").write_text("\n".join(base.SYMBOLS) + "\n", encoding="utf-8")
    imports, batch = base.exercise_hosts(package, work)
    record = base.manifest(package, version, configuration, revision, inputs, imports, batch, sdk)
    raw = encode(record)
    (package / "manifest.json").write_bytes(raw)
    return base.validate(package, digest(raw), work)


def build(args, work, core):
    check_core(core)
    base.toolchain()
    inputs, sources, configuration = compile_all(work, args.debug_symbols)
    basic = create_base(work, args.version, inputs, configuration)
    assemble(args, work, core, basic, sources)


def assemble(args, work, core, basic, sources):
    candidate = work / "candidate"
    pair = args.action == "build-pair"
    pins = {}
    for profile in PROFILES if pair else [args.profile]:
        package = candidate / profile if pair else candidate
        shutil.copytree(work / "base", package / "base")
        (package / "examples").mkdir()
        (package / "install/include").mkdir(parents=True)
        (package / "install/lib").mkdir()
        for name in (HEADER, library(profile)):
            shutil.copyfile(work / name, package / name)
        shutil.copyfile(work / "source/tools/sdk/extensions/consumer.c", package / SAMPLE)
        if profile == "bcl-aot":
            dll = work / "build/tools/aot/aot_test/fixture/bin/Release/net10.0/Scalar.dll"
            shutil.copyfile(dll, package / SCALAR)
        (package / "USAGE.txt").write_bytes(USAGE.encode("ascii"))
        host = work / profile
        host.mkdir()
        imports = link(package, profile, host)
        record = manifest(package, profile, args.version, basic, sources, imports)
        raw = encode(record)
        (package / "manifest.json").write_bytes(raw)
        check_tree(package, profile)
        replay(package, record, core, host)
        print(record["host_stdout"], flush=True)
        pins[profile] = digest(raw)
        if pair:
            (candidate / (profile + ".sha256")).write_text(pins[profile] + "\n", encoding="ascii")
    candidate.rename(args.package)
    for profile, pin in pins.items():
        print(f"{profile} manifest SHA256 {pin}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    for name in ("build", "build-pair", "verify"):
        cmd = actions.add_parser(name)
        cmd.add_argument("package", type=Path)
        cmd.add_argument("--corelib", type=Path, required=True)
        if name == "verify":
            cmd.add_argument("--sha256", required=True)
            cmd.add_argument("--cpp", action="store_true",
                             help="also verify the base and extension examples as C++17")
        else:
            cmd.add_argument("--version", required=True)
            cmd.add_argument("--debug-symbols", action="store_true")
            if name == "build":
                cmd.add_argument("--profile", choices=PROFILES, required=True)
    args = parser.parse_args()
    args.package = args.package.absolute()
    core = args.corelib.absolute()
    try:
        checking = args.action == "verify"
        parent = Path(tempfile.gettempdir()) if checking else args.package.parent
        if not checking:
            require(not args.package.exists(), "destination already exists")
            require(not parent.resolve().is_relative_to(ROOT), "choose output outside checkout")
            # vcvars64 sets Platform=x64, which redirects MSBuild fixture paths.
            os.environ.pop("Platform", None)
            scratch = Path(tempfile.mkdtemp(prefix="ncf-", dir=parent))
            try:
                build(args, scratch, core)
            except BaseException:
                print(f"Retained failed build: {scratch}", file=sys.stderr)
                raise
            require(scratch.resolve().parent == parent.resolve() and not scratch.is_symlink(),
                    "scratch directory changed")
            shutil.rmtree(scratch)
        else:
            with tempfile.TemporaryDirectory(prefix="ncf-", dir=parent) as scratch:
                verify(args.package, args.sha256, core, Path(scratch), cpp=args.cpp)
    except (OSError, RuntimeError, ValueError, TypeError, KeyError, AttributeError,
            subprocess.SubprocessError) as error:
        print(f"Development SDK rejected: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
