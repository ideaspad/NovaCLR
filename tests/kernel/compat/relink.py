"""Relink R0/R1/R3 and optional R6/R8/R9 objects against SDKs using MSVC x64.

From the repository root, with both Windows SDK archives under out/:
python -B tests/kernel/compat/relink.py --config Debug --r2 R2_SDK --r3 R3_SDK --out NEW_DIR

--prior OLD_DIR reuses verify.py's recorded R0.obj and R1.obj without compiling
either. Omit it to produce both from the archived headers and C11 clients.
--r3-include DIR tests only a proposed header against older libraries.
Add --r6 R6_SDK --cases KernelCases.dll to --r3 R3_SDK for all 20 links.
--r6-include DIR instead checks a candidate R6 header against R0 through R3.
Add --r8 R8_SDK and --r9 R9_SDK (or --r9-include DIR) to extend relinking
with frozen R8 and candidate R9 C11 objects and Wasm32 layout checks.
--wasm-bin DIR additionally checks layout with clang, wasm-ld and Node.
"""
import argparse
import json
from pathlib import Path
import shutil
import sys
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = Path.cwd()
LEGACY = ROOT / "tests/kernel/compat"
sys.path.insert(0, str(LEGACY))
from verify import audit, compile_client, digest, verify  # noqa: E402


def extract_sdk(package, folder, config):
    # Only consume the two known installation members. Never unpack executable
    # tooling or scripts from a previous release into the active source tree.
    with zipfile.ZipFile(package) as archive:
        for name in ("include/novaclr/api.h", "lib/novaclr.lib"):
            item = f"{config}/{name}"
            audit.require(archive.namelist().count(item) == 1, f"missing or duplicate {item}")
            destination = folder / name
            destination.parent.mkdir(parents=True)
            destination.write_bytes(archive.read(item))
    return folder


def old_clients(prior, config, sdks, work):
    if prior is None:
        prior = work / "baseline"
        verify(sdks["R0"], sdks["R1"], config, prior)
    record = json.loads((prior / "compat.json").read_text(encoding="utf-8"))
    audit.require(record["config"] == config, "prior build configuration mismatch")
    clients = {}
    for name in ("R0", "R1"):
        obj = prior / f"{name}.obj"
        expected = record["clients"][name]
        audit.require(digest(obj) == expected["object"], f"changed {name} object")
        audit.require(digest(prior / f"{name}.c") == expected["source"], f"changed {name} source")
        audit.require(digest(sdks[name] / "include/novaclr/api.h") == expected["header"],
                      f"{name} archived header does not match compilation record")
        for target in ("R0", "R1"):
            link = record["links"][f"{name}-on-{target}"]
            audit.require(link["object"] == expected["object"], f"{name} prior link mismatch")
        clients[name] = obj.resolve()
    return clients, record["clients"]


def wasm_layout(work, tools, include, client, expected):
    module = work / ("layout.wasm" if client == "R3" else f"layout-{client.lower()}.wasm")
    obj = work / f"layout-{client.lower()}.o"
    audit.run(work, tools / "clang.exe", "--target=wasm32-unknown-emscripten", "-std=c11",
              "-Wall", "-Wextra", "-Werror", "-ffreestanding", "-O2", "-I", include,
              "-c", f"{client}.c", "-o", obj)
    audit.run(work, tools / "wasm-ld.exe", "--no-entry", "--export=layout", obj,
              "-o", module)
    script = """const fs = require("node:fs");
const moduleBytes = fs.readFileSync(process.argv[1]);
const {layout} = new WebAssembly.Instance(new WebAssembly.Module(moduleBytes)).exports;
console.log(JSON.stringify(Array.from({length: Number(process.argv[2])}, (_, i) => layout(i))));"""
    sizes = json.loads(audit.run(work, "node", "-e", script, module, str(len(expected))))
    audit.require(sizes == expected, f"unexpected {client} wasm32 layout: {sizes}")
    print(f"{client} Wasm32 layout only:", sizes)
    return {"sizes": sizes, "module": digest(module)}


def run(options):
    work = options.out.resolve()
    work.mkdir(parents=True)
    config = options.config
    sdks = {}
    packages = {}
    for name, path in (("R0", options.r0_zip), ("R1", options.r1_zip)):
        packages[name] = digest(path)
        sdks[name] = extract_sdk(path, work / f"SDK-{name}", config)
    sdks["R2"] = options.r2.resolve(strict=True)
    if options.r3:
        sdks["R3"] = options.r3.resolve(strict=True)
        includes = {"R3": sdks["R3"] / "include"}
    else:
        includes = {"R3": options.r3_include.resolve(strict=True)}
    if options.r6:
        sdks["R6"] = options.r6.resolve(strict=True)
        includes["R6"] = sdks["R6"] / "include"
    elif options.r6_include:
        includes["R6"] = options.r6_include.resolve(strict=True)
    if options.r8:
        sdks["R8"] = options.r8.resolve(strict=True)
        includes["R8"] = sdks["R8"] / "include"
    if options.r9:
        sdks["R9"] = options.r9.resolve(strict=True)
        includes["R9"] = sdks["R9"] / "include"
    elif options.r9_include:
        includes["R9"] = options.r9_include.resolve(strict=True)
    if options.r6 or options.r9:
        cases = work / "KernelCases.dll"
        shutil.copyfile(options.cases, cases)
        packages[cases.name] = digest(cases)
        audit.require(packages[cases.name] == "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3",
                      "use KernelCases.dll from tests/kernel/reference/verify.ps1")

    clients, records = old_clients(options.prior, config, sdks, work)
    crt = "/MDd" if config == "Debug" else "/MD"
    consumer_map = {
        "R3": LEGACY / "r3_consumer.c",
        "R6": HERE / "r6_consumer.c",
        "R8": HERE / "r8_consumer.c",
        "R9": HERE / "r9_consumer.c",
    }
    for name, include in includes.items():
        source = work / f"{name}.c"
        shutil.copyfile(consumer_map[name], source)
        audit.require(include.name.lower() == "include", "supply the public include directory")
        clients[name] = compile_client(work, source, include.parent, crt)
        records[name] = {"source": digest(source), "object": digest(clients[name]),
                         "header": digest(include / "novaclr/api.h")}
    evidence = {"config": config, "packages": packages, "clients": records, "links": {}}
    if options.wasm_bin:
        tools = options.wasm_bin.resolve(strict=True)
        evidence["wasm32_layout_only"] = wasm_layout(work, tools, includes["R3"], "R3", [20, 40, 44, 8, 80])
        if "R6" in includes:
            evidence["wasm32_r6_layout_only"] = wasm_layout(
                work, tools, includes["R6"], "R6", [20, 40, 44, 48, 8, 80])
        if "R8" in includes:
            evidence["wasm32_r8_layout_only"] = wasm_layout(
                work, tools, includes["R8"], "R8", [20, 40, 44, 48, 64, 76, 16, 24])
        if "R9" in includes:
            evidence["wasm32_r9_layout_only"] = wasm_layout(
                work, tools, includes["R9"], "R9", [20, 40, 44, 48, 64, 76, 80, 32, 96, 28, 52])

    for target, sdk in sdks.items():
        archive = sdk / "lib/novaclr.lib"
        library_digest = digest(archive)
        for name, obj in clients.items():
            pair = f"{name}-on-{target}"
            exe = work / f"{pair}.exe"
            expected = records[name]["object"]
            audit.require(digest(obj) == expected, f"{pair} object changed before link")
            libraries = [archive, "bcrypt.lib"] if target in ("R3", "R6", "R8", "R9") else [archive]
            audit.run(work, "link", "/nologo", "/machine:x64", f"/out:{exe}", obj, *libraries)
            audit.require(digest(obj) == expected and digest(archive) == library_digest,
                          f"{pair} input changed during link")
            args = []
            if name == "R1":
                args = ["R0" if target == "R0" else "R1"]
            elif name == "R3":
                args = ["R3" if target in ("R6", "R8", "R9") else target]
            elif name == "R6":
                args = ["R6" if target in ("R8", "R9") else target]
            elif name in ("R8", "R9"):
                args = [target]
            result = audit.run(work, exe, *args).strip()
            print(f"{pair}: {result}")
            evidence["links"][pair] = {"object": expected, "archive": library_digest,
                                       "executable": digest(exe), "args": args, "result": result}
    (work / "relink.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", choices=("Debug", "Release"), required=True)
    parser.add_argument("--r0-zip", type=Path, default=ROOT / "out/NovaCLR-R0-win-x64-msvc.zip")
    parser.add_argument("--r1-zip", type=Path, default=ROOT / "out/NovaCLR-R1-win-x64-msvc.zip")
    parser.add_argument("--prior", type=Path)
    parser.add_argument("--r2", type=Path, required=True)
    candidate = parser.add_mutually_exclusive_group(required=True)
    candidate.add_argument("--r3", type=Path)
    candidate.add_argument("--r3-include", type=Path)
    extension = parser.add_mutually_exclusive_group()
    extension.add_argument("--r6", type=Path)
    extension.add_argument("--r6-include", type=Path)
    parser.add_argument("--r8", type=Path)
    r9_group = parser.add_mutually_exclusive_group()
    r9_group.add_argument("--r9", type=Path)
    r9_group.add_argument("--r9-include", type=Path)
    parser.add_argument("--cases", type=Path)
    parser.add_argument("--wasm-bin", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    if (options.r6 or options.r6_include) and not options.r3:
        parser.error("R6 verification requires the earlier --r3 SDK")
    if (options.r8 or options.r9 or options.r9_include) and not options.r3:
        parser.error("R8/R9 verification requires the earlier --r3 SDK")
    if bool(options.cases) != bool(options.r6 or options.r9):
        parser.error("use --cases with --r6 or --r9")
    run(options)
