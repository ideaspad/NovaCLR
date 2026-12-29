"""Build a Wasm32 static library and run identical C ABI clients on two installations."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
COMPAT = ROOT / "tests/compat"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_digest():
    inputs = [ROOT / "CMakeLists.txt", ROOT / "docs/contracts/novaclr.h", Path(__file__).resolve()]
    for suffix in ("*.cpp", "*.h", "*.inc"):
        inputs.extend((ROOT / "src").rglob(suffix))
    h = hashlib.sha256()
    for path in sorted(inputs):
        h.update(path.relative_to(ROOT).as_posix().encode() + b"\0")
        h.update(bytes.fromhex(digest(path)))
    return h.hexdigest()


def run(cwd, env, *args):
    command = [str(arg) for arg in args]
    result = subprocess.run(command, cwd=cwd, env=env, capture_output=True, timeout=360)
    if result.returncode:
        raise RuntimeError(f"{command} returned {result.returncode}\n"
                           + (result.stdout + result.stderr).decode("utf-8", errors="replace"))
    return result.stdout


class Toolchain:
    def __init__(self, packs):
        def tools(part):
            name = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
            return packs / name / "10.0.14/tools"

        sdk = tools("Sdk")
        self.node = shutil.which("node")
        if not self.node:
            raise RuntimeError("Node.js required")
        python = tools("Python") / "python.exe"
        self.cxx = [python, sdk / "emscripten/em++.py"]
        self.cc = [python, sdk / "emscripten/emcc.py"]
        self.ar = sdk / "bin/llvm-ar.exe"
        self.env = dict(os.environ, DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
                        DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk), DOTNET_EMSCRIPTEN_NODE_JS=self.node,
                        EM_CACHE=str(tools("Cache") / "emscripten/cache"))

    def build(self, out, jobs):
        # Use every translation unit of the root base library, including any
        # translation units not pulled into this particular client's image.
        build = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        match = re.search(r"add_library\(novaclr STATIC\s+([^)]+)\)", build)
        if not match:
            raise RuntimeError("Cannot locate novaclr target")
        sources = match[1].split()
        if len(set(sources)) != len(sources) or not all(
                re.fullmatch(r"src/[\w/]+\.cpp", s) for s in sources):
            raise RuntimeError("Review the changed CMake source list")
        for child in ("include", "lib", "objects"):
            (out / child).mkdir()
        shutil.copyfile(ROOT / "docs/contracts/novaclr.h", out / "include/novaclr.h")

        def compile_item(pair):
            index, source = pair
            obj = f"objects/{index}.o"
            run(out, self.env, *self.cxx, "-std=c++17", "-fexceptions", "-O1", "-Iinclude",
                "-I", ROOT / "src", "-Wall", "-Wextra", "-Werror", "-c", ROOT / source, "-o", obj)
            return obj

        with ThreadPoolExecutor(max_workers=jobs) as pool:
            objects = list(pool.map(compile_item, enumerate(sources)))
        lib = out / "lib/libnovaclr.a"
        run(out, self.env, self.ar, "rcs", lib, *objects)
        print("Wasm32 objects", len(objects), "library", digest(lib), flush=True)
        return lib


def prepare(name, work):
    """Produce the reference once. Neither client can regenerate a fixture."""
    work.mkdir()
    if name in ("ref_struct_exec", "wide_struct"):
        fixture = "RefStruct" if name == "ref_struct_exec" else "WideStruct"
        (work / "fixture").mkdir()
        (work / "oracle").mkdir()
        for file in (fixture + ".cs", fixture + ".csproj"):
            shutil.copyfile(COMPAT / name / file, work / "fixture" / file)
        for file in ("Oracle.csproj", "Program.cs"):
            shutil.copyfile(COMPAT / name / file, work / "oracle" / file)
        env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
        run(work, env, "dotnet", "build", "oracle/Oracle.csproj", "-c", "Release",
            "-m:1", "-p:NuGetAudit=false", "--disable-build-servers", "--nologo")
        output = work / "oracle/bin/Release/net10.0"
        run(work, env, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll", work / "cases.txt")
        return [output / (fixture + ".dll"), work / "cases.txt"], None
    sys.path.insert(0, str(COMPAT))
    try:
        from importlib import import_module
        driver = import_module(name + ".verify")
    finally:
        sys.path.pop(0)
    if name in ("generic_owner_exec", "generic_static_exec"):
        driver.verify(work, None)
        owner = name == "generic_owner_exec"
        dll = work / "bin/Oracle/release" / ("OwnerExec.dll" if owner else "StaticExec.dll")
        if owner:
            return [dll, work / "owners.txt"], None
        # The same ABI client checks both invalid generic-static accesses
        # after replaying the valid input in two independent contexts.
        return [dll, work / "statics.txt", work / "readonly.dll", work / "mismatch.dll"], None
    if name in ("struct_array_exec", "array_ops"):
        driver.run(work, None)
        dll = "StructArray.dll" if name == "struct_array_exec" else "ArrayProbe.dll"
        return [work / "reference/bin/Release/net10.0" / dll, work / "expected.txt"], None
    if name == "fnptr_local":
        driver.verify(work, None)
        return [work / "Oracle/bin/Release/net10.0/PointerLocals.dll",
                work / "reference.tsv", work / "Rejected.dll"], None
    if name == "typed_handlers":
        dll, rows = driver.build(work)
        return [dll, work / "fault.dll"], rows
    if name == "linq_exec":
        dll, rows, expected = driver.prepare(work)
        return [dll, rows], [expected]
    if name in ("dynamic_strings", "virtual_delegates"):
        return list(driver.prepare(work)), None
    raise ValueError(name)


def reusable_inputs(folder, pin):
    """Validate just the prior fixtures. No old executable or VM result is used."""
    from check_pair import SUITES, require

    raw = (folder / "summary.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == pin, "prior input summary")
    previous = json.loads(raw)
    require(set(previous["suites"]) == set(SUITES), "prior suites")
    result = {}
    for name, names in SUITES.items():
        # Their reference includes independent stdout not present in the input
        # files. Run the original generator for these two groups every time.
        if name in ("typed_handlers", "linq_exec"):
            continue
        row = previous["suites"][name]
        client = "consumer.cpp" if name == "virtual_delegates" else "consumer.c"
        require(row["client"] == digest(COMPAT / name / client), name + " changed consumer")
        paths = [folder / name / f for f in names]
        require(row["inputs"] == {f.name: digest(f) for f in paths}, name + " prior inputs")
        result[name] = (paths, row["inputs"])
    return result


def string_images(work, x86):
    """The clients share the same caller and rows, but require target-width IL images."""
    from priority_framework import PINNED

    if x86 is None:
        raise ValueError("supply --dotnet-x86 for the Wasm32 dynamic string client")
    roots = {"win-x64": Path(shutil.which("dotnet")).resolve(strict=True).parent,
             "win-x86": x86.resolve(strict=True).parent}
    staged = {}
    for target, root in roots.items():
        (work / target).mkdir()
        for file in ("System.Runtime.dll", "System.Private.CoreLib.dll"):
            relative = target + "/" + file
            shutil.copyfile(root / "shared/Microsoft.NETCore.App/10.0.14" / file, work / relative)
            staged[relative] = digest(work / relative)
            if staged[relative] != PINNED[target][file]:
                raise ValueError("wrong string framework image " + relative)
    return staged


def replay(tools, lib, install, out, revision, prior=None, prior_pin=None, jobs=3, dotnet_x86=None):
    header = install / "include/novaclr.h"
    native = install / "lib/novaclr.lib"
    if (install / "manifest.json").exists() or digest(header) != digest(out / "include/novaclr.h"):
        raise ValueError("Provide a matching, trusted CMake installation")
    report = {"source_sha256": revision, "interpreter": True, "optimization": "-O1",
              "subject": "NovaCLR C ABI static interpreter", "backend": "Windows x64 and Node Wasm32",
              "library": digest(lib), "windows_library": digest(native), "header": digest(header),
              "node": run(out, tools.env, tools.node, "--version").decode().strip(),
              "emcc": run(out, tools.env, *tools.cc, "--version").decode().splitlines()[0],
              "suites": {}}
    reuse = reusable_inputs(prior, prior_pin) if prior else {}
    if reuse:
        report["reused_inputs"] = {"summary_sha256": prior_pin, "suites": sorted(reuse)}
    suites = ("ref_struct_exec", "wide_struct", "generic_static_exec", "generic_owner_exec",
              "fnptr_local", "struct_array_exec", "linq_exec", "array_ops", "dynamic_strings",
              "typed_handlers", "virtual_delegates")

    def run_pair(name):
        work = out / name
        work.mkdir()
        if name in reuse:
            inputs, expected = reuse[name][0], None
        else:
            inputs, expected = prepare(name, work / "reference")
        cpp = name == "virtual_delegates"
        source = COMPAT / name / ("consumer.cpp" if cpp else "consumer.c")
        client = "client" + source.suffix
        shutil.copyfile(source, work / client)
        embed = []
        files = {}
        for path in inputs:
            shutil.copyfile(path, work / path.name)
            if path.name in files or digest(work / path.name) != digest(path):
                raise RuntimeError(f"Ambiguous or changed input {path}")
            files[path.name] = digest(path)
            embed.extend(["--embed-file", path.name + "@/" + path.name])
        if name in reuse and files != reuse[name][1]:
            raise RuntimeError(f"{name}: changed input during copy")
        dependencies = string_images(work, dotnet_x86) if name == "dynamic_strings" else {}
        platforms = {"windows": "win-x64/", "wasm": "win-x86/"}
        for file in dependencies:
            if file.startswith(platforms["wasm"]):
                embed.extend(["--embed-file", file + "@/" + file])
        msvc = ["/TP", "/EHsc", "/std:c++17"] if cpp else ["/TC", "/std:c11"]
        emcc = [*tools.cxx, "-std=c++17", "-fexceptions"] if cpp else [*tools.cc, "-std=c11"]
        run(work, tools.env, "cl", "/nologo", *msvc, "/MD", "/W4", "/WX", "/utf-8",
            "/I" + str(header.parent), client, "/Feclient.exe", "/link", "/machine:x64", native)
        run(work, tools.env, *emcc, "-Wall", "-Wextra", "-Werror",
            "-O1", "-I../include", "-c", client, "-o", "client.o")
        run(work, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node",
            "-sALLOW_MEMORY_GROWTH", "client.o", lib, *embed, "-o", "client.js")
        with (work / "client.wasm").open("rb") as stream:
            if stream.read(8) != b"\0asm\1\0\0\0":
                raise RuntimeError(f"{name}: missing Wasm module")
        outputs = {}
        for target, command in (("windows", [work / "client.exe"]), ("wasm", [tools.node, "client.js"])):
            images = [file for file in dependencies if file.startswith(platforms[target])]
            raw = run(work, tools.env, *command, *files, *images)
            (work / (target + ".txt")).write_bytes(raw)
            outputs[target] = raw.decode("utf-8").splitlines()
        rows = outputs["windows"]
        if not rows or outputs["wasm"] != rows or (expected is not None and rows != expected):
            raise RuntimeError(f"{name}: mismatch, see {work}")
        if any(digest(work / p) != h for p, h in {**files, **dependencies}.items()):
            raise RuntimeError("Inputs changed during execution")
        print(name, "Windows x64 and Wasm32 matched", len(rows), "output lines", flush=True)
        return {"inputs": files, "client": digest(work / client),
                **({"framework_sha256": dependencies} if dependencies else {}),
                "wasm": digest(work / "client.wasm"), "js": digest(work / "client.js"),
                "exe": digest(work / "client.exe"), "lines": len(rows),
                "normalized_output": hashlib.sha256("\n".join(rows).encode()).hexdigest()}

    # Only replay cached fixtures in background workers. The uncached generators
    # manipulate sys.path, so keep all calls to prepare() on the main thread.
    with ThreadPoolExecutor(max_workers=max(1, min(jobs - 1, 2))) as pool:
        pending = {name: pool.submit(run_pair, name) for name in suites if jobs > 1 and name in reuse}
        for name in suites:
            if name not in pending:
                report["suites"][name] = run_pair(name)
        for name, future in pending.items():
            report["suites"][name] = future.result()
    if digest(lib) != report["library"] or digest(native) != report["windows_library"]:
        raise RuntimeError("Library changed during execution")
    if source_digest() != revision or digest(header) != report["header"]:
        raise RuntimeError("Source or installation changed during execution")
    if prior and reusable_inputs(prior, prior_pin) != reuse:
        raise RuntimeError("Prior fixtures changed during execution")
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--packs", type=Path, required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--dotnet-x86", type=Path, required=True, help="Microsoft .NET 10.0.14 x86 dotnet.exe")
    parser.add_argument("--jobs", type=int, choices=range(1, 9), default=3)
    parser.add_argument("--reuse-inputs", type=Path, help="Previous trusted wasm32 fixture directory")
    parser.add_argument("--reuse-sha256", help="Previously saved SHA-256 of its summary.json")
    args = parser.parse_args()
    if (args.reuse_inputs is None) != (args.reuse_sha256 is None):
        parser.error("--reuse-inputs and --reuse-sha256 must be supplied together")
    if args.reuse_inputs:
        args.reuse_inputs = args.reuse_inputs.resolve()
        args.reuse_sha256 = args.reuse_sha256.lower()
        reusable_inputs(args.reuse_inputs, args.reuse_sha256)
    out = args.out.resolve()
    out.mkdir(parents=True)
    tools = Toolchain(args.packs.resolve())
    revision = source_digest()
    lib = tools.build(out, args.jobs)
    replay(tools, lib, args.install.resolve(), out, revision, args.reuse_inputs, args.reuse_sha256,
           args.jobs, args.dotnet_x86)


if __name__ == "__main__":
    main()
