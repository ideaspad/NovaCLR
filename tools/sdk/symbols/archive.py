"""TASK-010 private Windows x64 symbols. Trusted self-built inputs only.

In an x64 MSVC prompt, build the local SDK with --debug-symbols. Keep the
trusted SDK manifest digest separately and verify the SDK with its own tool.
Run archive.py create --sdk PACKAGE --sdk-sha256 PIN --out PRIVATE. Also pass
--corelib PATH for bcl and bcl-aot. Keep the printed symbol digest separately.
Run archive.py verify --sdk PACKAGE --archive PRIVATE --sha256 SYMBOL_PIN to
recheck both identities and hashes without executing the archived EXE. Add
--lines in the x64 MSVC prompt to resolve library source lines again.
Run rejections.py with the same verify arguments and any required --corelib
to link a second host and reject swapped pairs before replaying the original.

Archives are local only. Embedded CodeView records and private PDBs can
contain source paths. They are not SDK contents and must not be distributed.
"""

import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import uuid


def require(ok, message):
    if not ok:
        raise ValueError(message)


class IndexInfo(ctypes.Structure):
    # Windows SDK DbgHelp.h, SYMSRV_INDEX_INFOW
    _fields_ = [
        ("size_of_struct", ctypes.c_uint32),
        ("file", ctypes.c_wchar * 261),
        ("stripped", ctypes.c_int32),
        ("timestamp", ctypes.c_uint32),
        ("size", ctypes.c_uint32),
        ("dbgfile", ctypes.c_wchar * 261),
        ("pdbfile", ctypes.c_wchar * 261),
        ("guid", ctypes.c_ubyte * 16),
        ("signature", ctypes.c_uint32),
        ("age", ctypes.c_uint32),
    ]


def identity(path):
    require(os.name == "nt", "requires Windows DbgHelp")
    reader = ctypes.WinDLL("dbghelp.dll", winmode=0x800).SymSrvGetFileIndexInfoW
    reader.argtypes = [ctypes.c_wchar_p, ctypes.POINTER(IndexInfo), ctypes.c_uint32]
    reader.restype = ctypes.c_int32
    info = IndexInfo()
    info.size_of_struct = ctypes.sizeof(info)
    require(reader(str(path.absolute()), ctypes.byref(info), 0), "cannot read CodeView identity")
    guid = uuid.UUID(bytes_le=bytes(info.guid))
    require(guid.int and info.age > 0, "missing GUID or age")
    return str(guid), info.age


def check_pair(exe: Path, pdb: Path) -> tuple[str, int]:
    with exe.open("rb") as binary:
        require(binary.read(2) == b"MZ", "missing executable")
        binary.seek(60)
        binary.seek(int.from_bytes(binary.read(4), "little"))
        require(binary.read(6) == b"PE\0\0\x64\x86", "expected PE x64")
    with pdb.open("rb") as symbols:
        require(symbols.read(24) == b"Microsoft C/C++ MSF 7.00", "expected MSF PDB")
    key = identity(exe)
    require(key == identity(pdb), "PDB GUID or age mismatch")
    return key


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def read_manifest(path, pin):
    raw = path.read_bytes()
    require(hashlib.sha256(raw).hexdigest() == pin, "manifest digest mismatch")
    return json.loads(raw)


def sdk_files(sdk, pin):
    # Paths are selected here, never passed through from a manifest.
    top = read_manifest(sdk / "manifest.json", pin)
    profile = top["profile"]
    full = profile in ("bcl", "bcl-aot")
    require(full or profile == "local-C01-C02", "unsupported SDK profile")
    base = sdk / "base" if full else sdk
    scalar = read_manifest(base / "manifest.json", top["base_sha256"]) if full else top
    for entry in (top, scalar):
        require(entry["target"] == "windows-x64" and entry["abi"] == 1 and
                entry["product_enabled"] is False, "expected a local Windows x64 v1 SDK")
    require(scalar["format"] == 3 and "/Z7" in scalar["configuration"].split(),
            "need format 3 built with --debug-symbols")

    def checked(root, entry, name):
        path = root / name
        require(digest(path) == entry["sha256"][name], f"SDK component mismatch {name}")
        return path

    files = {
        "novaclr.lib": checked(base, scalar, "lib/novaclr.lib"),
        "novaclr.h": checked(base, scalar, "include/novaclr.h"),
        "Probe.dll": checked(base, scalar, "examples/Probe.dll"),
    }
    if not full:
        files["host.c"] = checked(base, scalar, "examples/scalar_consumer.c")
    else:
        require(top["format"] == 1, "unrecognized extension manifest")
        lib = "novaclr_bcl_aot.lib" if profile == "bcl-aot" else "novaclr_bcl.lib"
        files[lib] = checked(sdk, top, "install/lib/" + lib)
        files["novaclr_extensions.h"] = checked(sdk, top, "install/include/novaclr_extensions.h")
        files["host.c"] = checked(sdk, top, "examples/consumer.c")
        if profile == "bcl-aot":
            files["Scalar.dll"] = checked(sdk, top, "examples/Scalar.dll")
    return top, files


def run(work, *args):
    proc = subprocess.run(args, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          timeout=180)
    if proc.returncode:
        sys.stderr.buffer.write(proc.stdout[-2048:])
        raise ValueError(f"{Path(args[0]).name} failed ({proc.returncode})")
    return proc.stdout.decode("ascii", errors="replace")


def link(work, sdk, pin, corelib):
    top, files = sdk_files(sdk, pin)
    for name, source in files.items():
        shutil.copyfile(source, work / name)
    libs = [name for name in files if name.endswith(".lib")]
    for name in libs:
        # A missing compiler PDB must never be hidden by ignoring LNK4099.
        headers = run(work, "dumpbin", "/nologo", "/headers", name)
        require(".debug$S" in headers and ".debug$T" in headers,
                f"no embedded CodeView information in {name}")
    defines = ["/DNOVACLR_WITH_AOT=1"] if "Scalar.dll" in files else []
    run(work, "cl", "/nologo", "/TC", "/std:c11", "/MD", "/O2", "/Z7", "/W4", "/WX",
        "/utf-8", "/I.", *defines, "host.c", "/Fehost.exe", "/link", "/MACHINE:X64",
        "/WX", "/DEBUG:FULL", "/INCREMENTAL:NO", "/PDB:host.pdb", "/PDBALTPATH:host.pdb",
        *libs)
    args = ["Probe.dll"]
    if "novaclr_extensions.h" in files:
        require(corelib is not None, "extension SDK requires --corelib")
        require(digest(corelib) == top["corelib"]["sha256"], "external CoreLib mismatch")
        args.insert(0, corelib.absolute())
        if defines:
            args.append("Scalar.dll")
    output = run(work, work / "host.exe", *args)
    require(output.splitlines() == top["host_stdout"].splitlines(), "SDK replay failed")
    return libs


def resolve_line(work, archive, profile):
    source = Path(__file__).resolve().with_name("line.cpp")
    run(work, "cl", "/nologo", "/std:c++17", "/W4", "/WX", "/EHsc", source, "dbghelp.lib")
    extra = [profile] if profile != "local-C01-C02" else []
    output = run(archive, work / "line.exe", *extra).splitlines()
    require(output, "empty line evidence")
    line = output[0]
    require(re.fullmatch(r"novaclr_create context\.cpp [1-9][0-9]*", line),
            "missing library source line")
    for detail in output[1:]:
        print(detail)
    return line


def record(archive, sdk, pin, source_line):
    top, files = sdk_files(sdk, pin)
    names = ["host.exe", "host.pdb"]
    for name, path in files.items():
        if name.endswith(".lib"):
            require(digest(path) == digest(archive / name), "different static library")
            names.append(name)
    guid, age = check_pair(archive / "host.exe", archive / "host.pdb")
    return {
        "format": 1, "private": True, "target": "windows-x64", "profile": top["profile"],
        "version": top["version"], "sdk_sha256": pin, "guid": guid, "age": age,
        "source_line": source_line, "link": "/DEBUG:FULL /INCREMENTAL:NO",
        "sha256": {name: digest(archive / name) for name in names},
    }


def verify(archive, sdk, pin):
    expected = read_manifest(archive / "manifest.json", pin)
    actual = record(archive, sdk, expected["sdk_sha256"], expected["source_line"])
    require(expected == actual, "symbol manifest or component mismatch")
    require({p.name for p in archive.iterdir()} == set(actual["sha256"]) | {"manifest.json"},
            "unexpected archive entry")
    return actual


def create(sdk, sdk_pin, destination, corelib):
    require(not destination.exists(), "archive destination already exists")
    require(not destination.resolve().is_relative_to(sdk.resolve()), "keep archive outside SDK")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        work = Path(tmp).absolute()
        libs = link(work, sdk, sdk_pin, corelib)
        staged = work / "archive"
        staged.mkdir()
        for name in ("host.exe", "host.pdb", *libs):
            shutil.move(work / name, staged / name)
        source_line = resolve_line(work, staged, read_manifest(sdk / "manifest.json", sdk_pin)["profile"])
        info = record(staged, sdk, sdk_pin, source_line)
        manifest = staged / "manifest.json"
        manifest.write_bytes((json.dumps(info, indent=2, sort_keys=True) + "\n").encode("ascii"))
        pin = digest(manifest)
        verify(staged, sdk, pin)
        staged.rename(destination)
        return pin


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("create")
    build.add_argument("--sdk", type=Path, required=True)
    build.add_argument("--sdk-sha256", required=True)
    build.add_argument("--corelib", type=Path)
    build.add_argument("--out", type=Path, required=True)
    replay = commands.add_parser("verify")
    replay.add_argument("--sdk", type=Path, required=True)
    replay.add_argument("--archive", type=Path, required=True)
    replay.add_argument("--sha256", required=True)
    replay.add_argument("--lines", action="store_true")
    args = parser.parse_args()
    if args.command == "create":
        pin = create(args.sdk, args.sdk_sha256, args.out, args.corelib)
        print(f"private symbols manifest SHA256 {pin}")
    else:
        info = verify(args.archive, args.sdk, args.sha256)
        if args.lines:
            with tempfile.TemporaryDirectory() as tmp:
                found = resolve_line(Path(tmp), args.archive, info["profile"])
                require(found == info["source_line"], "source line mismatch")
        print(f"GUID {info['guid']} age {info['age']} {info['source_line']} OK")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print(f"symbol archive failed: {error}", file=sys.stderr)
        sys.exit(1)
