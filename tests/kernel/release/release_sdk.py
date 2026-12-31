"""Build or verify a local Release-only SDK and a separately pinned private archive.

Requires trusted local inputs, x64 MSVC PowerShell, CMake, Ninja and Python 3.11+.
See release_sdk.txt. No distribution, signing or approval operation exists here.
"""
import argparse
import base64
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess
import sys
import uuid
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED, BadZipFile

HERE = Path(__file__).resolve().parent
SDK = "NovaCLR-win-x64-Release.zip"
PRIVATE = "NovaCLR-win-x64-PrivateSymbols.zip"
WASM_SDK = "NovaCLR-wasm32-Release.zip"
SUMS = "SHA256SUMS.txt"
LIB = "lib/novaclr.lib"
WASM_LIB = "lib/libnovaclr.a"
TOOL = "bin/ncr_aot.exe"
BASE = ("include/novaclr/api.h", LIB, "lib/cmake/NovaCLR/NovaCLRConfig.cmake",
        "lib/cmake/NovaCLR/NovaCLRTargets.cmake", "lib/cmake/NovaCLR/NovaCLRTargets-release.cmake")
OPTION = (TOOL, "share/novaclr/aot/mixed.h", "share/novaclr/aot/static_package.h")
DOCS = ("LICENSE", "THIRD_PARTY_NOTICES.txt", "consumer/main.c", "consumer/CMakeLists.txt",
        "README.txt", "release.json")
WASM_BASE = ("include/novaclr/api.h", WASM_LIB, "lib/cmake/NovaCLR/NovaCLRConfig.cmake",
             "lib/cmake/NovaCLR/NovaCLRTargets.cmake", "lib/cmake/NovaCLR/NovaCLRTargets-release.cmake")
WASM_DOCS = ("LICENSE", "THIRD_PARTY_NOTICES.txt", "consumer/wasm_consumer.c",
             "consumer/wasm_consumer.js", "README.txt", "release.json", "source.sha256")
WASM_WINDOWS_ONLY = {"src/pal/windows_timer.cpp", "src/threading/timer_producer.cpp"}
WASM_CASES_SHA256 = "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3"
SYMBOLS = ("probe.exe", "probe.pdb", "probe.map", "src/host/api.cpp", "source.sha256",
           "symbols.json", "LICENSE", "THIRD_PARTY_NOTICES.txt")
LINK = ("/DEBUG:FULL", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/PDBALTPATH:%_PDB%")
WASM_README = b"""NovaCLR local wasm32 Release candidate. Unpublished. No compatibility approval.
Built for Emscripten 3.1.56 (wasm32, -std=c++17 -fwasm-exceptions).
Only the C header include/novaclr/api.h defines the public ABI (sole export ncr_query).
R7 timers and R9 seal_profile honestly return NCR_UNSUPPORTED on Wasm32.
The archive contains no Microsoft framework assemblies or Emscripten runtime tools.
Paths embedded during compilation are remapped under /NovaCLR/source.
This archive is for local validation only. Distribution has not been approved.
"""
README = b"""NovaCLR local win-x64 Release candidate. Unpublished. No compatibility approval.
Use MSVC x64 with /MD, matching Release configuration, CMake and Ninja.
From this directory in a fresh PowerShell developer shell run
  cmake -S consumer -B check -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl "-DCMAKE_PREFIX_PATH=$PWD"
  cmake --build check
  ctest --test-dir check --no-tests=error --output-on-failure
Only the C header defines the public ABI. The generator, if present, is offline.
The SDK contains no Microsoft framework or VC runtime DLLs. Supply compatible
system dependencies separately. This archive is for local validation only.
Object debug records are embedded. For your final native host use /DEBUG:FULL
and retain the exact linked executable, its PDB and source revision privately.
Map X:\\NovaCLR\\source to the matching source tree for debugging.
The internal symbol archive records this entire ZIP's SHA-256. A diagnostic
probe PDB cannot symbolize a different final executable.
"""


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def encode(obj):
    return (json.dumps(obj, indent=2, sort_keys=True) + "\n").encode()


def sums(files):
    return "".join(f"{digest(files[p])}  {p}\n" for p in sorted(files) if p != SUMS).encode()


def archive(path, files):
    files[SUMS] = sums(files)
    with ZipFile(path, "x") as z:
        for name in sorted(files):
            z.writestr(ZipInfo(name), files[name], compress_type=ZIP_DEFLATED)
    return digest(path.read_bytes())


def read(path, pin, base, extra):
    data = path.read_bytes()
    require(digest(data) == pin.lower(), f"wrong ZIP digest {path.name}")
    with ZipFile(io.BytesIO(data)) as z:
        items = z.infolist()
        names = {e.filename for e in items}
        require(len(names) == len(items) and all(e.orig_filename == e.filename for e in items)
                and names in ({*base, SUMS}, {*base, *extra, SUMS}), "unexpected archive members")
        files = {e.filename: z.read(e) for e in items}
    require(sums(files) == files[SUMS], "member digest mismatch")
    return files


def run(work, label, cmd, codes=(0,), isolated=False):
    env = None
    if isolated:
        win = os.environ["SystemRoot"]
        env = {"SystemRoot": win, "PATH": str(Path(win) / "System32"), "TEMP": str(work), "TMP": str(work)}
    cmd = list(map(str, cmd))
    proc = subprocess.run(cmd, cwd=work, env=env, capture_output=True, timeout=900, check=False)
    (work / (label + ".json")).write_bytes(encode({"command": cmd, "code": proc.returncode}))
    data = proc.stdout + proc.stderr
    (work / (label + ".log")).write_bytes(data)
    require(proc.returncode in codes, f"{label} failed in {work}")
    require(not re.search(rb"\b(?:D9002|D9007|LNK4044|LNK4099)\b", data), f"ignored option or missing symbols: {label}")
    return data.decode("utf8", "replace")


def mapped(source, build):
    # Pass paths as individual CL options. Never rewrite a finished object.
    roots = [(source, r"X:\NovaCLR\source"), (build, r"X:\NovaCLR\build")]
    for variable, dst in (("ProgramFiles(x86)", r"X:\Toolchain"), ("ProgramFiles", r"X:\Tools")):
        if variable in os.environ:
            roots.append((Path(os.environ[variable]), dst))
    return ["/experimental:deterministic", *(f"/pathmap:{src}={dst}" for src, dst in roots)]


def path_check(files, roots=()):
    # Ignore unrelated binary byte pairs that happen to resemble drive names.
    # Reject stable absolute-path markers in printable ASCII and UTF-16LE.
    markers = {"\\Users\\", "/Users/", "\\Program Files", "/Program Files"}
    for root in (*roots, Path.home()):
        markers.update((str(root), root.as_posix()))
    for name, data in files.items():
        for marker in markers:
            require(marker.encode() not in data and marker.encode("utf-16le") not in data,
                    f"private path marker in {name}")
        for path in re.finditer(rb"[A-Za-z]:[\\/][a-zA-Z0-9 _.-]{2,}[\\/][a-zA-Z0-9_.-]+", data):
            require(path[0].startswith((b"X:\\NovaCLR\\", b"X:\\Toolchain\\", b"X:\\Tools\\")),
                    f"unexpected absolute path in {name}")


def pdb_info(data):
    # MSF 7.00, stream 1 header. Read only the identity, not symbol names.
    require(data.startswith(b"Microsoft C/C++ MSF 7.00\r\n\x1aDS\0\0\0"), "bad PDB signature")
    block, _, blocks, size, _, page = struct.unpack_from("<6I", data, 32)
    require(block in (512, 1024, 2048, 4096) and blocks * block == len(data), "bad PDB block size")
    count = (size + block - 1) // block
    require(0 < count <= block // 4, "bad PDB directory")
    indices = struct.unpack_from(f"<{count}I", data, block * page)
    directory = b"".join(data[i*block:(i+1)*block] for i in indices)[:size]
    total, first, second = struct.unpack_from("<3I", directory)
    require(total >= 2 and 28 <= second <= len(data), "missing PDB info")
    offset = 4 + total * 4 + (0 if first == 0xFFFFFFFF else (first + block - 1) // block * 4)
    info = struct.unpack_from("<I", directory, offset)[0] * block
    age, guid = struct.unpack_from("<I16s", data, info + 8)
    return str(uuid.UUID(bytes_le=guid)), age


def pdb_match(exe, pdb, name, parser):
    guid, age = parser(pdb)
    require(guid not in ("ffffffff-ffff-ffff-ffff-ffffffffffff", "00000000-0000-0000-0000-000000000000"),
            "non-distinguishing PDB identity")
    expected = b"RSDS" + uuid.UUID(guid).bytes_le + age.to_bytes(4, "little") + name.encode() + b"\0"
    require(exe.count(expected) == 1, f"wrong PDB or absolute PDB path {name}")
    return {"guid": guid, "age": age, "sha256": digest(pdb)}


def inspect(files, private, pin, parser):
    path_check(files)
    lib = files[LIB]
    require(lib.startswith(b"!<arch>\n") and b".debug$S" in lib and b".debug$T" in lib
            and b"X:\\NovaCLR\\source\\src\\host\\api.cpp" in lib and
            b"RuntimeLibrary=MD_DynamicRelease" in lib and b"MDd_DynamicDebug" not in lib,
            "wrong Release object records")
    require(b"novaclr.pdb" not in lib.lower(), "unexpected shared compiler PDB")
    release = json.loads(files["release.json"])
    proof = json.loads(private["symbols.json"])
    require(release["configuration"] == "Release" and release["target"] == "win-x64" and
            release["published"] is False and release["crt"] == "/MD" and
            release["library"] == digest(lib) and release["header"] == digest(files[BASE[0]]) and
            release["aot_tool"] == (TOOL in files) and release["symbols"] == PRIVATE,
            "wrong release configuration")
    require(proof["sdk"] == pin.lower() and proof["library"] == digest(lib)
            and release["source_manifest"] == digest(private["source.sha256"]), "unrelated symbols")
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.txt"):
        require(private[name] == files[name], "notice mismatch")
    require(b"MIT License" in files["LICENSE"] and b"Distribution has not been approved" in
            files["THIRD_PARTY_NOTICES.txt"], "missing licensing scope")
    require((digest(private["src/host/api.cpp"]) + "  src/host/api.cpp\n").encode()
            in private["source.sha256"].splitlines(keepends=True), "wrong source identity")
    require(("ncr_aot.pdb" in private) == (TOOL in files), "inconsistent optional tool")
    metadata = {"probe": pdb_match(private["probe.exe"], private["probe.pdb"], "probe.pdb", parser)}
    if TOOL in files:
        metadata["tool"] = pdb_match(files[TOOL], private["ncr_aot.pdb"], "ncr_aot.pdb", parser)
    require(proof["pdb"] == metadata, "symbol metadata drift")


def probe(work, files, from_sdk=False):
    work.mkdir()
    for name in ("probe.exe", "probe.pdb"):
        (work / name).write_bytes(files[name])
    line = run(work, "symbolized", [work / "probe.exe"], isolated=True).strip()
    symbol, path, number = line.rsplit(",", 2)
    require(symbol == "ncr_query" and path == r"X:\NovaCLR\source\src\host\api.cpp", "wrong source path")
    lines = files["src/host/api.cpp"].decode("utf8").splitlines()
    require(0 < int(number) <= len(lines) and "ncr_query" in lines[int(number) - 1], "wrong source line")
    absent = work / "without-pdb"
    absent.mkdir()
    shutil.copyfile(work / "probe.exe", absent / "probe.exe")
    missing = run(absent, "missing", [absent / "probe.exe"], (3,), True)
    require(missing.strip() == "-,-,0", "symbols available without local PDB")
    print("Recovered", line, "from", "fresh SDK link" if from_sdk else "private bundle")
    return line


def link(work, prefix, parser):
    work.mkdir()
    source = HERE / "release_probe.cpp"
    command = ["cl.exe", "/nologo", "/O2", "/W4", "/WX", "/std:c++17", "/utf-8", "/EHsc", "/Z7",
               "/MD", "/I" + str(prefix / "include"), source, "/Fe:probe.exe", "/link", prefix / LIB,
               "bcrypt.lib", "dbghelp.lib", *LINK, "/PDB:probe.pdb", "/MAP:probe.map"]
    run(work, "link", command)
    files = {p: (work / p).read_bytes() for p in ("probe.exe", "probe.pdb", "probe.map")}
    pdb_match(files["probe.exe"], files["probe.pdb"], "probe.pdb", parser)
    require(any(b"ncr_query" in line and b"novaclr:" in line.lower()
                for line in files["probe.map"].splitlines()), "query not from shipped archive")
    return files


def verify(work, sdk, pin, symbols, symbols_pin, parser):
    files = read(sdk, pin, (*BASE, *DOCS), OPTION)
    private = read(symbols, symbols_pin, SYMBOLS, ("ncr_aot.pdb",))
    inspect(files, private, pin, parser)
    work.mkdir()
    prefix = work / "moved SDK"
    for name, data in files.items():
        path = prefix / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for cfg in ("Release", "Debug"):
        command = ["cmake", "-S", prefix / "consumer", "-B", cfg, "-G", "Ninja",
                   "-DCMAKE_C_COMPILER=cl", "-DCMAKE_BUILD_TYPE=" + cfg, "-DCMAKE_PREFIX_PATH=" + str(prefix)]
        if cfg == "Debug":
            result = run(work, "wrong-configuration", command, (1,))
            require("No NovaCLR import for" in result, "unexpected Debug rejection")
            continue
        run(work, "configure-consumer", command)
        run(work, "build-consumer", ["cmake", "--build", cfg])
        run(work, "test-consumer", ["ctest", "--test-dir", cfg, "--no-tests=error", "--output-on-failure"])
        run(work, "direct-consumer", [work / cfg / "novaclr_consumer.exe"], isolated=True)
    if TOOL in files:
        run(work, "tool-help", [prefix / TOOL, "--help"], isolated=True)
    original = probe(work / "moved probe", private)
    fresh = link(work / "new host", prefix, parser)
    fresh["src/host/api.cpp"] = private["src/host/api.cpp"]
    repeated = probe(work / "moved new host", fresh, True)
    require(original == repeated, "changed line after relink")
    result = {"sdk": pin, "private": symbols_pin, "source": original, "relinked": repeated,
              "tool": TOOL in files, "published": False}
    (work / "verified.json").write_bytes(encode(result))


def source_manifest(source, aot_tool):
    sys.path.insert(0, str(source / "tests/kernel"))
    from dependencies import rules
    units = rules.production_files(aot_tool=aot_tool)
    manifest_names = {*units, "LICENSE", "THIRD_PARTY_NOTICES.txt", "CMakeLists.txt",
                      "cmake/msvc_dependencies.py", "cmake/NovaCLRConfig.cmake",
                      "tests/kernel/consumer/CMakeLists.txt", "tests/kernel/consumer/main.c",
                      "tests/kernel/dependencies/rules.py", "tests/kernel/dependencies/audit.py"}
    return {name: digest((source / name).read_bytes()) for name in manifest_names}


def build(args, parser):
    source, work = args.source, args.out
    before = source_manifest(source, args.aot_tool)
    from dependencies import audit
    directory, prefix = work / "build", work / "install"
    build_inputs = "".join(f"{before[p]}  {p}\n" for p in sorted(before)).encode()
    flags = ["/O2", "/Ob2", "/DNDEBUG", "/Z7", *mapped(source, directory)]
    command = ["cmake", "-S", source, "-B", directory, "-G", "Ninja", "-DCMAKE_C_COMPILER=cl",
               "-DCMAKE_CXX_COMPILER=cl", "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF",
               "-DNOVACLR_MSVC_SOURCE_DEPENDENCIES=ON", "-DPython3_EXECUTABLE=" + sys.executable,
               "-DNOVACLR_BUILD_AOT_TOOL=" + ("ON" if args.aot_tool else "OFF"),
               "-DCMAKE_CXX_FLAGS_RELEASE=" + subprocess.list2cmdline(flags),
               "-DCMAKE_STATIC_LINKER_FLAGS_RELEASE=/Brepro",
               "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=" + " ".join(LINK)]
    run(work, "configure", command)
    run(work, "build", ["cmake", "--build", directory, "--parallel", args.jobs])
    run(work, "install", ["cmake", "--install", directory, "--prefix", prefix])
    with contextlib.chdir(directory):
        audit.audit_headers(source, directory, args.aot_tool)
        audit.audit_targets(directory, prefix, "Release", {}, args.aot_tool)
        audit.audit_archive(prefix)
        audit.audit_interface(prefix)
    require(all(digest((source / p).read_bytes()) == h for p, h in before.items()), "source changed during build")
    files = {p: (prefix / p).read_bytes() for p in BASE + (OPTION if args.aot_tool else ())}
    require(digest(files[BASE[0]]) == before[BASE[0]], "installed header drift")
    require(files[LIB][24:36].strip() == b"-1", "librarian did not honor deterministic timestamps")
    if args.aot_tool:
        for path in OPTION[1:]:
            require(digest(files[path]) == before["src/aot/" + Path(path).name], "generator header drift")
    for name in ("consumer/main.c", "consumer/CMakeLists.txt"):
        files[name] = (source / "tests/kernel" / name).read_bytes()
    files["LICENSE"] = (source / "LICENSE").read_bytes()
    notice = "THIRD_PARTY_NOTICES.txt"
    files[notice] = (HERE / "release_notices.txt").read_bytes() + b"\n" + (source / notice).read_bytes()
    files["README.txt"] = README
    files["release.json"] = encode(dict(configuration="Release", target="win-x64", published=False,
                                        source_manifest=digest(build_inputs), aot_tool=args.aot_tool,
                                        symbols=PRIVATE, debug_records="MSVC /Z7", crt="/MD",
                                        header=digest(files[BASE[0]]), library=digest(files[LIB])))
    path_check(files, (source, work))
    private = link(work / "diagnostic", prefix, parser)
    private.update({"src/host/api.cpp": (source / "src/host/api.cpp").read_bytes(),
                    "source.sha256": build_inputs, "LICENSE": files["LICENSE"], notice: files[notice]})
    bindings = {"probe": pdb_match(private["probe.exe"], private["probe.pdb"], "probe.pdb", parser)}
    if args.aot_tool:
        private["ncr_aot.pdb"] = (directory / "ncr_aot.pdb").read_bytes()
        bindings["tool"] = pdb_match(files[TOOL], private["ncr_aot.pdb"], "ncr_aot.pdb", parser)
    pin = archive(work / SDK, files)
    private["symbols.json"] = encode(dict(sdk=pin, library=digest(files[LIB]), pdb=bindings,
                                          scope="private diagnostic host and optional offline tool only"))
    inspect(files, private, pin, parser)
    symbols_pin = archive(work / PRIVATE, private)
    verify(work / "verified", work / SDK, pin, work / PRIVATE, symbols_pin, parser)
    (work / "pins.txt").write_text(f"{pin}  {SDK}\n{symbols_pin}  {PRIVATE}\n", encoding="utf8")
    print((work / "pins.txt").read_text(encoding="utf8"))


def _wasm_emscripten(packs, pack_version, node, work):
    def tools(kind):
        return packs / f"Microsoft.NET.Runtime.Emscripten.3.1.56.{kind}.win-x64" / pack_version / "tools"
    sdk = tools("Sdk")
    em = sdk / "emscripten"
    python = tools("Python") / "python.exe"
    cache = tools("Cache") / "emscripten/cache"
    for item in (python, em / "emcc.py", em / "em++.py", cache / "sysroot",
                 sdk / "bin/llvm-ar.exe", sdk / "bin/llvm-readobj.exe", sdk / "bin/llvm-nm.exe"):
        require(item.exists(), f"missing Emscripten tool: {item}")
    env = os.environ.copy()
    env.update(
        EM_CACHE=str(cache),
        EM_CONFIG=str(em / ".emscripten"),
        DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
        DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
        DOTNET_EMSCRIPTEN_NODE_JS=str(node),
        EMSDK_PYTHON=str(python),
        PYTHONDONTWRITEBYTECODE="1",
        TEMP=str(work),
        TMP=str(work),
    )
    return env, sdk, em, python, cache


def _run_env(work, label, cmd, env, codes=(0,)):
    cmd = list(map(str, cmd))
    proc = subprocess.run(cmd, cwd=work, env=env, capture_output=True, timeout=900, check=False)
    (work / (label + ".json")).write_bytes(encode({"command": cmd, "code": proc.returncode}))
    data = proc.stdout + proc.stderr
    (work / (label + ".log")).write_bytes(data)
    require(proc.returncode in codes, f"{label} failed in {work}: {data.decode('utf8', 'replace')[-1500:]}")
    return data.decode("utf8", "replace")


def wasm_units_from_rules(source):
    rules = runpy.run_path(str(source / "tests/kernel/dependencies/rules.py"))
    return {u: h for u, h in rules["UNITS"].items() if u not in WASM_WINDOWS_ONLY}


def source_manifest_wasm(source):
    units = wasm_units_from_rules(source)
    manifest_names = set(units)
    for headers in units.values():
        manifest_names.update(headers)
    manifest_names.update((
        "LICENSE", "THIRD_PARTY_NOTICES.txt", "CMakeLists.txt", "cmake/NovaCLRConfig.cmake",
        "tests/kernel/release/wasm_consumer.c", "tests/kernel/release/wasm_consumer.js",
        "tests/kernel/dependencies/rules.py",
    ))
    return units, {name: digest((source / name).read_bytes()) for name in manifest_names}


def wasm_manifest_units(manifest_bytes):
    lines = manifest_bytes.decode("utf8").splitlines()
    units = []
    seen_paths = set()
    for line in lines:
        parts = line.split("  ", 1)
        require(len(parts) == 2 and re.fullmatch(r"[0-9a-f]{64}", parts[0]) and parts[1],
                "invalid wasm32 source.sha256 line")
        rel = parts[1]
        require(rel not in seen_paths, f"duplicate source.sha256 entry: {rel}")
        seen_paths.add(rel)
        if rel.startswith("src/") and rel.endswith(".cpp"):
            units.append(rel)
    require(len(units) > 0, "no src/*.cpp units in wasm32 source.sha256")
    expected_members = [Path(u).name + ".o" for u in units]
    require(len(expected_members) == len(set(expected_members)), "ambiguous wasm32 unit basenames")
    return units, expected_members


def wasm_check_archive_file(archive_path, llvm_bin, work, expected_count=None, expected_members=None):
    members = subprocess.check_output(
        [str(llvm_bin / "llvm-ar.exe"), "t", str(archive_path)], cwd=work, text=True, timeout=120
    ).splitlines()
    require(len(members) > 0 and len(set(members)) == len(members), "ambiguous or empty Wasm archive")
    if expected_count is not None:
        require(len(members) == expected_count, f"expected {expected_count} Wasm objects, got {len(members)}")
    if expected_members is not None:
        require(sorted(members) == sorted(expected_members), "Wasm archive member set mismatch")
    info = subprocess.check_output(
        [str(llvm_bin / "llvm-readobj.exe"), "--file-headers", str(archive_path)], cwd=work, text=True, timeout=120
    )
    require(re.findall(r"^Format: (.*)$", info, re.M) == ["WASM"] * len(members)
            and re.findall(r"^Arch: (.*)$", info, re.M) == ["wasm32"] * len(members)
            and re.findall(r"^AddressSize: (.*)$", info, re.M) == ["32bit"] * len(members),
            "archive contains non-wasm32 object")
    symbols = subprocess.check_output(
        [str(llvm_bin / "llvm-nm.exe"), "--extern-only", "--defined-only", "--format=posix", str(archive_path)],
        cwd=work, text=True, timeout=120,
    )
    external = []
    member = None
    for line in symbols.splitlines():
        if line.endswith(":"):
            member = line[:-1]
        elif line and not line.startswith("_Z"):
            if line == "__cpp_exception W 0 0":
                continue
            name, kind, *_ = line.split()
            external.append((member, name, kind))
    require(external == [("api.cpp.o", "ncr_query", "T")], f"Wasm C symbol mismatch: {external}")
    return members


def inspect_wasm(files, roots=(), llvm_bin=None, work=None, expected_objects=None):
    path_check(files, roots)
    lib = files[WASM_LIB]
    require(lib.startswith(b"!<arch>\n"), "missing Wasm32 archive header")
    manifest_units, expected_members = wasm_manifest_units(files["source.sha256"])
    if expected_objects is not None:
        require(len(manifest_units) == expected_objects,
                f"wasm32 source manifest unit count {len(manifest_units)} != {expected_objects}")
    release = json.loads(files["release.json"])
    require(release["configuration"] == "Release" and release["target"] == "wasm32"
            and release["published"] is False and release["aot_tool"] is False
            and release["library"] == digest(lib)
            and release["header"] == digest(files[WASM_BASE[0]])
            and release["source_manifest"] == digest(files["source.sha256"])
            and release["c_exports"] == ["ncr_query"]
            and type(release["objects"]) is int
            and release["objects"] == len(manifest_units),
            "wrong wasm32 release configuration")
    require(b"MIT License" in files["LICENSE"]
            and b"Distribution has not been approved" in files["THIRD_PARTY_NOTICES.txt"],
            "missing licensing scope")
    require((digest(files[WASM_BASE[0]]) + "  include/novaclr/api.h\n").encode()
            in files["source.sha256"].splitlines(keepends=True), "wrong source identity")
    for path in WASM_BASE[2:]:
        text = files[path].decode("utf8")
        require(not re.search(r"[A-Za-z]:[\\/]|\\\\", text), f"absolute path in {path}")
    require("NovaCLR::novaclr" in files["lib/cmake/NovaCLR/NovaCLRTargets.cmake"].decode("utf8"),
            "missing exported Wasm32 CMake target")
    if llvm_bin is not None and work is not None:
        check_lib = work / "inspect-libnovaclr.a"
        check_lib.write_bytes(lib)
        wasm_check_archive_file(check_lib, llvm_bin, work,
                                expected_count=len(manifest_units),
                                expected_members=expected_members)
        check_lib.unlink()
    return release


def verify_wasm(work, sdk_zip, pin, packs, pack_version, node, cases_path, browsers=()):
    files = read(sdk_zip, pin, (*WASM_BASE, *WASM_DOCS), ())
    work.mkdir()
    em_env, sdk_tools, em, em_py, cache = _wasm_emscripten(packs, pack_version, node, work)
    release = inspect_wasm(files, llvm_bin=sdk_tools / "bin", work=work)

    prefix = work / "moved SDK"
    for name, data in files.items():
        path = prefix / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    cases_bytes = cases_path.read_bytes()
    require(digest(cases_bytes) == WASM_CASES_SHA256, "unexpected KernelCases.dll digest")

    # Compile pure-C11 consumer strictly against relocated include/ and verify depfile headers.
    consumer_dir = work / "consumer-link"
    consumer_dir.mkdir()
    _run_env(consumer_dir, "emcc-consumer", [
        em_py, "-B", em / "emcc.py", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
        "-MD", "-MF", "consumer.d", "-I", prefix / "include", "-c",
        prefix / "consumer/wasm_consumer.c", "-o", "consumer.o",
    ], em_env)
    dep_text = (consumer_dir / "consumer.d").read_text(encoding="utf8").replace("\\\n", " ")
    dep_items = [p.replace("\\ ", " ") for p in re.findall(r"(?:\\ |[^\s])+", dep_text.split(":", 1)[1])]
    expected_header = (prefix / "include/novaclr/api.h").resolve()
    allowed_sys = [(cache / "sysroot/include").resolve(),
                   *(p.resolve() for p in (sdk_tools / "lib/clang").glob("*/include"))]
    seen_header = False
    for dep in dep_items:
        resolved = Path(dep).resolve()
        if resolved == (prefix / "consumer/wasm_consumer.c").resolve():
            continue
        if resolved == expected_header:
            seen_header = True
            continue
        require(any(resolved.is_relative_to(root) for root in allowed_sys),
                f"consumer header escaped relocated Wasm32 SDK: {resolved}")
    require(seen_header, "consumer did not include relocated api.h")

    _run_env(consumer_dir, "emxx-link", [
        em_py, "-B", em / "em++.py", "-O2", "-std=c++17", "-fwasm-exceptions",
        "consumer.o", prefix / WASM_LIB,
        "-sMODULARIZE=1", "-sEXPORT_NAME=createWasmSdk", "-sALLOW_MEMORY_GROWTH=1",
        "-sEXPORTED_FUNCTIONS=_malloc,_free,_verify_wasm_sdk", "--no-entry",
        "-o", "consumer.js",
    ], em_env)

    wasm_bytes = (consumer_dir / "consumer.wasm").read_bytes()
    payload = json.dumps({
        "wasm": base64.b64encode(wasm_bytes).decode("ascii"),
        "cases": base64.b64encode(cases_bytes).decode("ascii"),
    })
    driver = (prefix / "consumer/wasm_consumer.js").read_text(encoding="utf8")
    (consumer_dir / "run.cjs").write_text(
        driver + f'\nverifyWasmSdk(require("./consumer.js"), {payload})'
        '.then(console.log).catch((e) => { console.error(e); process.exitCode = 1; });\n',
        encoding="utf8",
    )
    node_out = _run_env(consumer_dir, "node-verify", [node, "run.cjs"], em_env).strip()
    require(node_out.startswith("PASS wasm32-release-sdk "), f"unexpected Node output: {node_out}")
    node_ver = subprocess.check_output([str(node), "--version"], text=True, timeout=30).strip()

    browser_results = []
    if browsers:
        html = (
            '<!doctype html><body>pending<script src="consumer.js"></script><script>\n'
            + driver + f'\nverifyWasmSdk(createWasmSdk, {payload}).then((r) => {{'
            'document.body.textContent = navigator.userAgent + " | " + r;'
            '}).catch((e) => {document.body.textContent = String(e);});</script></body>'
        )
        page = consumer_dir / "run.html"
        page.write_text(html, encoding="utf8")
        for idx, browser in enumerate(browsers):
            browser_exe = Path(shutil.which(str(browser)) or browser).resolve()
            dom = _run_env(consumer_dir, f"browser{idx}", [
                browser_exe, "--headless", "--no-first-run", "--disable-background-networking",
                f"--user-data-dir={consumer_dir / f'profile{idx}'}",
                "--virtual-time-budget=15000", "--dump-dom", page.as_uri(),
            ], em_env)
            match = re.search(r"<body>([^<]+) \| " + re.escape(node_out) + r"</body>", dom)
            require(match is not None, f"Headless browser mismatch for Wasm32 SDK: {browser}")
            browser_results.append(match.group(1))

    result = {
        "sdk": pin.lower(),
        "target": "wasm32",
        "configuration": "Release",
        "objects": release["objects"],
        "c_exports": release["c_exports"],
        "node": node_ver,
        "browsers": browser_results,
        "result": node_out,
        "consumer_wasm_bytes": len(wasm_bytes),
        "consumer_wasm_sha256": digest(wasm_bytes),
        "published": False,
    }
    (work / "verified-wasm32.json").write_bytes(encode(result))
    print(f"Wasm32 Release SDK verified ({node_ver}, browsers={len(browser_results)}): {node_out}")
    return result


def wasm_prefix_flags(source, directory, packs):
    remap = [
        f"-ffile-prefix-map={source.as_posix()}=/NovaCLR/source",
        f"-ffile-prefix-map={str(source)}=/NovaCLR/source",
        f"-ffile-prefix-map={directory.as_posix()}=/NovaCLR/build",
        f"-ffile-prefix-map={str(directory)}=/NovaCLR/build",
        f"-ffile-prefix-map={packs.as_posix()}=/NovaCLR/packs",
        f"-ffile-prefix-map={str(packs)}=/NovaCLR/packs",
        f"-fdebug-prefix-map={source.as_posix()}=/NovaCLR/source",
        f"-fdebug-prefix-map={str(source)}=/NovaCLR/source",
    ]
    return subprocess.list2cmdline(["-O2", "-DNDEBUG", "-g0", *remap])


def build_wasm(args):
    require(not args.aot_tool, "--wasm32 cannot be combined with --aot-tool")
    require(args.packs and args.cases, "--wasm32 build requires --packs and --cases")
    source, work = args.source, args.out
    packs = args.packs.resolve()
    node = Path(shutil.which(args.node) or args.node).resolve()
    require(node.is_file(), "node executable not found")

    units, before = source_manifest_wasm(source)
    build_inputs = "".join(f"{before[p]}  {p}\n" for p in sorted(before)).encode()
    directory, prefix = work / "build", work / "install"
    em_env, sdk_tools, em, em_py, cache = _wasm_emscripten(packs, args.pack_version, node, work)

    cxx_flags = wasm_prefix_flags(source, directory, packs)
    c_flags = cxx_flags
    _run_env(work, "configure-wasm", [
        "cmake", "-S", source, "-B", directory, "-G", "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={em / 'cmake/Modules/Platform/Emscripten.cmake'}",
        "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        f"-DCMAKE_CXX_FLAGS_RELEASE={cxx_flags}",
        f"-DCMAKE_C_FLAGS_RELEASE={c_flags}",
        f"-DCMAKE_INSTALL_PREFIX={prefix}",
    ], em_env)
    _run_env(work, "build-wasm", ["cmake", "--build", directory, "--target", "install",
                                  "--parallel", str(args.jobs)], em_env)

    # Reuse verify_wasm_graph.py exact unit, dep, archive, and install invariants.
    graph_mod = runpy.run_path(str(source / "tests/kernel/targets/verify_wasm_graph.py"))
    graph_mod["check_inputs"](source, directory, units, sdk_tools, cache.parents[1])
    members = graph_mod["check_archive"](sdk_tools, directory, prefix / WASM_LIB, units)
    graph_mod["check_install"](source, prefix)
    require(all(digest((source / p).read_bytes()) == h for p, h in before.items()),
            "source changed during Wasm32 build")

    em_ver = _run_env(work, "emcc-version", [em_py, "-B", em / "emcc.py", "--version"], em_env).splitlines()[0]
    files = {p: (prefix / p).read_bytes() for p in WASM_BASE}
    files["consumer/wasm_consumer.c"] = (source / "tests/kernel/release/wasm_consumer.c").read_bytes()
    files["consumer/wasm_consumer.js"] = (source / "tests/kernel/release/wasm_consumer.js").read_bytes()
    files["LICENSE"] = (source / "LICENSE").read_bytes()
    notice = "THIRD_PARTY_NOTICES.txt"
    files[notice] = (HERE / "release_notices.txt").read_bytes() + b"\n" + (source / notice).read_bytes()
    files["README.txt"] = WASM_README
    files["source.sha256"] = build_inputs
    files["release.json"] = encode({
        "configuration": "Release",
        "target": "wasm32",
        "published": False,
        "aot_tool": False,
        "emscripten": em_ver,
        "pack_version": args.pack_version,
        "objects": len(members),
        "c_exports": ["ncr_query"],
        "source_manifest": digest(build_inputs),
        "header": digest(files[WASM_BASE[0]]),
        "library": digest(files[WASM_LIB]),
    })
    inspect_wasm(files, roots=(source, work, packs), llvm_bin=sdk_tools / "bin",
                 work=work, expected_objects=len(units))
    pin = archive(work / WASM_SDK, files)
    verify_wasm(work / "verified", work / WASM_SDK, pin, packs, args.pack_version,
                node, args.cases.resolve(), args.browser)
    (work / "pins.txt").write_text(f"{pin}  {WASM_SDK}\n", encoding="utf8")
    print((work / "pins.txt").read_text(encoding="utf8"))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    mode = cli.add_subparsers(dest="command", required=True)
    create = mode.add_parser("build")
    replay = mode.add_parser("verify")
    for parser in (create, replay):
        parser.add_argument("--out", type=lambda p: Path(p).resolve(), required=True)
        parser.add_argument("--wasm32", action="store_true",
                            help="build or verify NovaCLR-wasm32-Release.zip instead of win-x64")
        parser.add_argument("--packs", type=Path, help="Microsoft Emscripten 3.1.56 packs directory (--wasm32)")
        parser.add_argument("--pack-version", default="10.0.16")
        parser.add_argument("--node", default="node")
        parser.add_argument("--cases", type=Path, help="Reference KernelCases.dll (--wasm32)")
        parser.add_argument("--browser", action="append", default=[],
                            help="Optional Chromium executable for headless Wasm32 verification")
    create.add_argument("--source", type=lambda p: Path(p).resolve(), required=True)
    create.add_argument("--aot-tool", action="store_true")
    create.add_argument("--jobs", type=int, default=4)
    replay.add_argument("--sdk", type=Path, required=True)
    replay.add_argument("--sha256", required=True)
    replay.add_argument("--symbols", type=Path)
    replay.add_argument("--symbols-sha256")
    args = cli.parse_args()
    require(not args.out.exists(), "new output directory required")
    if args.command == "build":
        require(args.jobs > 0 and not args.out.is_relative_to(args.source), "invalid jobs or output location")
        if args.wasm32:
            require(not args.aot_tool, "--wasm32 cannot be combined with --aot-tool")
            require(args.packs and args.cases, "--wasm32 build requires --packs and --cases")
            args.out.mkdir()
            build_wasm(args)
        else:
            args.out.mkdir()
            build(args, pdb_info)
    else:
        if args.wasm32:
            require(args.packs and args.cases, "--wasm32 verify requires --packs and --cases")
            node = Path(shutil.which(args.node) or args.node).resolve()
            require(node.is_file(), "node executable not found")
            verify_wasm(args.out, args.sdk, args.sha256, args.packs.resolve(),
                        args.pack_version, node, args.cases.resolve(), args.browser)
        else:
            require(args.symbols and args.symbols_sha256,
                    "win-x64 verify requires --symbols and --symbols-sha256")
            verify(args.out, args.sdk, args.sha256, args.symbols, args.symbols_sha256, pdb_info)
    print("Local verification only. Not approved for distribution.")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, struct.error, BadZipFile, KeyError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(f"Release SDK check failed: {error}")
