"""R1/R2 Wasm32 experiment on Windows. First run tests/kernel/reference/verify.ps1.

python -B tests/kernel/targets/verify_wasm.py --packs <dotnet/packs> --out <new-dir>
    --cases <original/KernelCases.dll> --probe <Probe.dll> [--browser <chrome.exe>]

Python 3.11+, dotnet 10.0.403, CMake, Ninja, Node 22+ and Microsoft Emscripten
3.1.56 SDK, Python and Cache packs. No installation. Optional --generated
checks three standalone functions from tests/kernel/aot/verify.ps1 Generated.cpp,
without artifact registration or mixed managed calls. --aot-tool points to the
matching host SDK bin/ncr_aot executable and verifies an actual Wasm32 static
provider with a compiled Statics root and interpreted generic callees. --r1-prefix optionally
replays the first Statics rejection in a separate Node process linked to the
prior single-kernel R1 installation. --negative-fx tests the R3 API's rejection
of the three Windows implementation assemblies. Never distribute the local
test payload. Exit 0 requires all selected checks to match. Inspect *.log on failure.
"""

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
CASES = "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3"
PROBE = "414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95"
WINDOWS = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}


def executable(name):
    found = shutil.which(name)
    if not found:
        raise FileNotFoundError(name)
    return Path(found).resolve()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def configure(packs, version, node, out):
    def tools(kind):
        return packs / f"Microsoft.NET.Runtime.Emscripten.3.1.56.{kind}.win-x64" / version / "tools"

    sdk = tools("Sdk")
    em = sdk / "emscripten"
    python = tools("Python") / "python.exe"
    cache = tools("Cache") / "emscripten/cache"
    for item in (python, em / "em++.py", cache / "sysroot", sdk / "bin/clang++.exe"):
        if not item.exists():
            raise FileNotFoundError(item)
    env = os.environ.copy()
    env.update(EM_CACHE=str(cache), EM_CONFIG=str(em / ".emscripten"),
               DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
               DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk), DOTNET_EMSCRIPTEN_NODE_JS=str(node),
               EMSDK_PYTHON=str(python), PYTHONDONTWRITEBYTECODE="1",
               TEMP=str(out), TMP=str(out), DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_NOLOGO="1", DOTNET_CLI_HOME=str(out))
    return env, em, python


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--packs", required=True, type=Path)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--cases", required=True, type=Path)
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--dotnet", default="dotnet")
    parser.add_argument("--node", default="node")
    parser.add_argument("--browser", action="append", default=[],
                        help="Chromium executable with headless --dump-dom, repeat per browser")
    parser.add_argument("--generated", type=Path, help="AOT experiment Generated.cpp")
    parser.add_argument("--aot-tool", type=Path, help="Installed native ncr_aot host executable")
    parser.add_argument("--r1-prefix", type=Path, help="Prior Wasm32 R1 installation for negative replay")
    parser.add_argument("--negative-fx", type=Path, help="10.0.14 win-x64 implementation directory")
    options = parser.parse_args()
    out = options.out.resolve()
    if out.is_relative_to(ROOT):
        parser.error("Use a new output directory outside the checkout")
    out.mkdir(parents=True, exist_ok=False)
    print(f"Wasm32 evidence in {out}", flush=True)
    node = executable(options.node)
    dotnet = executable(options.dotnet)
    env, em, python = configure(options.packs.resolve(), options.pack_version, node, out)

    def run(name, *args, expected_exit=0):
        with (out / f"{name}.log").open("wb") as log:
            result = subprocess.run(args, env=env, cwd=out, timeout=240, stdout=log,
                                    stderr=subprocess.STDOUT, check=False)
        output = (out / f"{name}.log").read_text(encoding="utf-8", errors="replace")
        if result.returncode != expected_exit:
            raise RuntimeError(f"{name} exited {result.returncode}\n{output[-3000:]}")
        return output.strip()

    inputs = {"backends": ["_run_inputs"]}
    hashes = {}

    def add_image(key, path, expected=None):
        data = path.read_bytes()
        hashes[key] = digest(data)
        if expected is not None and hashes[key] != expected:
            raise ValueError(f"{key} input differs from the reference fixture")
        inputs[key] = base64.b64encode(data).decode("ascii")

    add_image("cases", options.cases, CASES)
    add_image("probe", options.probe, PROBE)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    for arch in ("x64", "x86"):
        (out / arch).mkdir()
        image = out / arch / "KernelCases.dll"
        run(arch, dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
            "-target:library", "-optimize+", "-deterministic+", f"-platform:{arch}",
            f"-out:{image}", f"-r:{ref / 'System.Runtime.dll'}", f"-r:{ref / 'System.Collections.dll'}",
            ROOT / "docs/examples/kernel/KernelCases.cs")
        add_image(arch, image)

    compiler = run("emcc", python, "-B", em / "emcc.py", "--version").splitlines()[0]
    node_version = run("node-version", node, "--version")
    run("configure", "cmake", "-S", ROOT, "-B", "build", "-G", "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={em / 'cmake/Modules/Platform/Emscripten.cmake'}",
        "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", f"-DCMAKE_INSTALL_PREFIX={out / 'stage'}")
    run("build", "cmake", "--build", "build", "--target", "install", "--parallel", "3", "--verbose")
    sdk = out / "relocated"
    (out / "stage").rename(sdk)
    library = sdk / "lib/libnovaclr.a"
    hashes["library"] = digest(library.read_bytes())
    hashes["header"] = digest((sdk / "include/novaclr/api.h").read_bytes())
    build = json.loads((out / "build/compile_commands.json").read_text(encoding="utf-8"))
    for command in build:
        source = Path(command["file"])
        if source.suffix == ".cpp" and "-fwasm-exceptions" not in command["command"]:
            raise ValueError(f"Missing target-side C++ exception handling in {source.name}")
        hashes[source.relative_to(ROOT).as_posix()] = digest(source.read_bytes())
    for name in ("bridge.c", "consumer.c", "driver.js", "generated.c", "verify_wasm.py"):
        hashes[name] = digest((HERE / name).read_bytes())

    def compile_c(name, prefix=sdk, label=""):
        flags = ["-DNCR_TEST_STATIC"] if options.aot_tool and not label and name == "consumer" else []
        run(label + name, python, "-B", em / "emcc.py", "-std=c11", "-O1", "-Wall", "-Wextra",
            "-Werror", *flags, "-I", prefix / "include", "-c", HERE / (name + ".c"),
            "-o", label + name + ".o")

    compile_c("consumer")
    run("bridge", em.parent / "bin/clang.exe", "--target=wasm32", "-O1", "-nostdlib", "-std=c11",
        "-Wl,--no-entry", "-Wl,--export=dispatch", "-Wl,--allow-undefined", "-o", "bridge.wasm",
        HERE / "bridge.c")
    add_image("bridge", out / "bridge.wasm")
    driver = (HERE / "driver.js").read_text(encoding="utf-8")

    def link(stem, objects):
        exports = ["_malloc", "_free", "_reject_platform", "_load_inputs", "_run_statics",
                   *inputs["backends"]]
        if inputs.get("negativeFramework"):
            exports.append("_reject_framework")
        if inputs.get("staticPackage"):
            exports.extend(["_static_entries", "_static_resumes"])
        run(stem + "-link", python, "-B", em / "em++.py", "-O1", "-std=c++17", "-fwasm-exceptions",
            *objects, "-sMODULARIZE=1", "-sEXPORT_NAME=createRuntime", "-sALLOW_MEMORY_GROWTH=1",
            "-sEXPORTED_FUNCTIONS=" + ",".join(exports), "--no-entry", "-o", stem + ".js")
        wasm = (out / (stem + ".wasm")).read_bytes()
        hashes[stem + ".wasm"] = digest(wasm)
        hashes[stem + ".js"] = digest((out / (stem + ".js")).read_bytes())
        payload = json.dumps(dict(inputs, kernel=base64.b64encode(wasm).decode("ascii")))
        script = (driver + f'\nverify(require("./{stem}.js"), ' + payload
                  + ').then(console.log).catch(e => {console.error(e); process.exitCode = 1;});')
        (out / (stem + ".cjs")).write_text(script, encoding="utf-8")
        return payload

    if options.r1_prefix:
        prior = options.r1_prefix.resolve()
        hashes["priorHeader"] = digest((prior / "include/novaclr/api.h").read_bytes())
        compile_c("consumer", prior, "prior-")
        archive = prior / "lib/libnovaclr.a"
        hashes["priorLibrary"] = digest(archive.read_bytes())
        link("prior", ["prior-consumer.o", archive])
        failure = run("prior-node", node, "prior.cjs", expected_exit=1)
        first = "Statics status=8 stage=8 token=06000004 il=00000002 steps=0 effects=0 result=2147483647"
        if first not in failure.splitlines():
            raise RuntimeError(f"Unexpected R1 failure: {failure}")
        print("R1 replay", first, flush=True)

    objects = ["consumer.o", library]
    if options.aot_tool:
        tool = options.aot_tool.resolve()
        private = tool.parent.parent / "share/novaclr"
        for path in (tool, private / "aot/static_package.h", private / "aot/mixed.h",
                     HERE / "wasm_static.cpp"):
            hashes[path.name] = digest(path.read_bytes())
        for header in ("mixed.h", "static_package.h"):
            if hashes[header] != digest((ROOT / "src/aot" / header).read_bytes()):
                raise ValueError(f"Host and target package headers differ: {header}")
        entry = ["root", "Nova.Tests.KernelCases", "Statics", "i32(i32)"]
        for arch in ("x86", "x64"):
            message = run("reject-" + arch, tool, "--target", "wasm32", "bad.cpp", "81",
                          "scalar", *entry, out / arch / "KernelCases.dll", expected_exit=1)
            if "Wasm32 requires an AnyCPU" not in message or (out / "bad.cpp").exists():
                raise RuntimeError(f"Failed to reject {arch} input: {message}")
        run("reject-managed", tool, "--target", "wasm32", "bad.cpp", "81", "managed", *entry,
            options.cases.resolve(), expected_exit=1)
        run("generate", tool, "--target", "wasm32", "generated.cpp", "81", "scalar", *entry,
            options.cases.resolve(), options.probe.resolve())
        hashes["provider"] = digest((out / "generated.cpp").read_bytes())
        run("compile-provider", python, "-B", em / "em++.py", "-std=c++17", "-fwasm-exceptions",
            "-O1", "-Wall", "-Wextra", "-Werror", "-I", private, "-I", out,
            "-c", HERE / "wasm_static.cpp", "-o", "provider.o")
        objects.insert(0, "provider.o")
        inputs["staticPackage"] = True
    if options.negative_fx:
        for name, expected in WINDOWS.items():
            add_image(name, options.negative_fx / name, expected)
        inputs["negativeFramework"] = list(WINDOWS)
        hashes["framework_target.c"] = digest((HERE / "framework_target.c").read_bytes())
        compile_c("framework_target")
        objects.insert(0, "framework_target.o")
    if options.generated:
        hashes["generated"] = digest(options.generated.read_bytes())
        compile_c("generated")
        objects.extend(["generated.o", options.generated.resolve()])
        inputs["backends"].append("_run_generated")
    payload = link("runtime", objects)
    result = run("node", node, "runtime.cjs")
    if not result.startswith("PASS wasm32 "):
        raise RuntimeError(f"Missing Node assertions: {result}")
    print(node_version, result, flush=True)
    browsers = []
    if options.browser:
        html = ('<!doctype html><body>pending<script src="runtime.js"></script><script>\n'
                + driver + '\nverify(createRuntime, ' + payload + ').then(result => {'
                'document.body.textContent = navigator.userAgent + " | " + result;'
                '}).catch(e => {document.body.textContent = String(e);});</script></body>')
        page = out / "run.html"
        page.write_text(html, encoding="utf-8")
        for i, browser in enumerate(options.browser):
            dom = run(f"browser{i}", executable(browser), "--headless", "--no-first-run",
                      "--disable-background-networking", f"--user-data-dir={out / f'profile{i}'}",
                      "--virtual-time-budget=15000", "--dump-dom", page.as_uri())
            match = re.search(r"<body>([^<]+) \| " + re.escape(result) + r"</body>", dom)
            if not match:
                raise RuntimeError(f"Browser did not match Node. Inspect {out / f'browser{i}.log'}")
            browsers.append(match.group(1))
            print(browsers[-1], result)
    summary = dict(target="wasm32", emscripten=compiler, pack=options.pack_version,
                   node=node_version, browsers=browsers, result=result, sha256=hashes)
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
