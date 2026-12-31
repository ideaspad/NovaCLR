"""Build or verify a local Release-only SDK and a separately pinned private archive.

Requires trusted local inputs, x64 MSVC PowerShell, CMake, Ninja and Python 3.11+.
See release_sdk.txt. No distribution, signing or approval operation exists here.
"""
import argparse
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import uuid
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED, BadZipFile

HERE = Path(__file__).resolve().parent
SDK = "NovaCLR-win-x64-Release.zip"
PRIVATE = "NovaCLR-win-x64-PrivateSymbols.zip"
SUMS = "SHA256SUMS.txt"
LIB = "lib/novaclr.lib"
TOOL = "bin/ncr_aot.exe"
BASE = ("include/novaclr/api.h", LIB, "lib/cmake/NovaCLR/NovaCLRConfig.cmake",
        "lib/cmake/NovaCLR/NovaCLRTargets.cmake", "lib/cmake/NovaCLR/NovaCLRTargets-release.cmake")
OPTION = (TOOL, "share/novaclr/aot/mixed.h", "share/novaclr/aot/static_package.h")
DOCS = ("LICENSE", "THIRD_PARTY_NOTICES.txt", "consumer/main.c", "consumer/CMakeLists.txt",
        "README.txt", "release.json")
SYMBOLS = ("probe.exe", "probe.pdb", "probe.map", "src/host/api.cpp", "source.sha256",
           "symbols.json", "LICENSE", "THIRD_PARTY_NOTICES.txt")
LINK = ("/DEBUG:FULL", "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/PDBALTPATH:%_PDB%")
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


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    mode = cli.add_subparsers(dest="command", required=True)
    create = mode.add_parser("build")
    replay = mode.add_parser("verify")
    for parser in (create, replay):
        parser.add_argument("--out", type=lambda p: Path(p).resolve(), required=True)
    create.add_argument("--source", type=lambda p: Path(p).resolve(), required=True)
    create.add_argument("--aot-tool", action="store_true")
    create.add_argument("--jobs", type=int, default=4)
    replay.add_argument("--sdk", type=Path, required=True)
    replay.add_argument("--sha256", required=True)
    replay.add_argument("--symbols", type=Path, required=True)
    replay.add_argument("--symbols-sha256", required=True)
    args = cli.parse_args()
    require(not args.out.exists(), "new output directory required")
    if args.command == "build":
        require(args.jobs > 0 and not args.out.is_relative_to(args.source), "invalid jobs or output location")
        args.out.mkdir()
        build(args, pdb_info)
    else:
        verify(args.out, args.sdk, args.sha256, args.symbols, args.symbols_sha256, pdb_info)
    print("Local verification only. Not approved for distribution.")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, struct.error, BadZipFile, KeyError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(f"Release SDK check failed: {error}")
