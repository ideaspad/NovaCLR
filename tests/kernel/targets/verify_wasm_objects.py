"""Wasm32 component tests, independent of the installed public ABI.

python -B tests/kernel/targets/verify_wasm_objects.py --packs <dotnet/packs>
    --fx <win-x64 shared/Microsoft.NETCore.App/10.0.14> --cases <KernelCases.dll>
    --out <new external directory> [--browser <chrome.exe>]

Use verify_wasm.py's Emscripten and Node environment. Every framework input
is a negative fixture. Keep the temporary data local. A nonzero exit indicates
a failure, including a missing prerequisite or a browser result mismatch.
"""

import argparse
import base64
import json
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify_wasm import CASES, WINDOWS, configure, digest, executable


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
UNITS = ("types/managed_layout.cpp", "gc/precise_heap.cpp", "vm/managed_access.cpp",
         "loader/framework_input.cpp", "metadata/cli_pe.cpp", "metadata/cli_tables.cpp",
         "metadata/cli_signature.cpp", "metadata/cli_image.cpp")
# Supply data to the test process only. The Wasm module contains no assemblies.
DRIVER = """
async function checkObjects(factory, data) {
    const m = await factory();
    for (const [name, b64] of Object.entries(data)) {
        const raw = atob(b64);
        const bytes = new Uint8Array(raw.length);
        for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
        m.FS_createDataFile("/", name, bytes, true, false);
    }
    const status = m._verify_objects();
    if (status !== 0) throw new Error("object check failed at " + status);
    return "PASS wasm32 objects, interior owner, win-x64 rejection";
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--packs", required=True, type=Path)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--fx", type=Path, required=True, help="Windows x64 negative fixtures")
    parser.add_argument("--cases", required=True, type=Path)
    parser.add_argument("--node", default="node")
    parser.add_argument("--browser", action="append", default=[])
    args = parser.parse_args()
    out = args.out.resolve()
    if out.is_relative_to(ROOT):
        parser.error("Use a new external directory")
    out.mkdir(parents=True, exist_ok=False)
    print("Wasm32 object evidence", out, flush=True)
    node = executable(args.node)
    env, em, python = configure(args.packs.resolve(), args.pack_version, node, out)

    def run(name, *command):
        log = out / (name + ".log")
        with log.open("wb") as stream:
            proc = subprocess.run(command, cwd=out, env=env, stdout=stream, stderr=subprocess.STDOUT,
                                  timeout=240, check=False)
        text = log.read_text(encoding="utf-8", errors="replace").strip()
        if proc.returncode:
            raise RuntimeError(f"{log.name} exit {proc.returncode}\n{text[-1800:]}")
        return text

    files = {}
    hashes = {}
    for name, expected in {**WINDOWS, "KernelCases.dll": CASES}.items():
        data = (args.fx / name if name in WINDOWS else args.cases).read_bytes()
        hashes[name] = digest(data)
        if hashes[name] != expected:
            raise ValueError(f"Wrong negative or control input {name}")
        files[name] = base64.b64encode(data).decode("ascii")
    (out / "inputs.js").write_text("const images = " + json.dumps(files) + ";\n", encoding="utf-8")
    compiler = run("compiler", python, "-B", em / "em++.py", "--version").splitlines()[0]
    units = [ROOT / "src" / path for path in UNITS] + [HERE / "objects.cpp"]
    for path in units + [HERE / "verify_wasm_objects.py"]:
        hashes[path.relative_to(ROOT).as_posix()] = digest(path.read_bytes())
    run("build", python, "-B", em / "em++.py", "-std=c++17", "-O1", "-Wall", "-Wextra",
        "-Werror", "-fwasm-exceptions", "-I", ROOT / "src", *units,
        "-sMODULARIZE=1", "-sEXPORT_NAME=createObjects", "-sALLOW_MEMORY_GROWTH=1",
        "-sEXPORTED_RUNTIME_METHODS=FS_createDataFile", "-sEXPORTED_FUNCTIONS=_verify_objects",
        "-sSINGLE_FILE=1", "--no-entry", "-o", "objects.js")
    hashes["objects.js"] = digest((out / "objects.js").read_bytes())
    runner = (out / "inputs.js").read_text(encoding="utf-8") + DRIVER
    runner += ('checkObjects(require("./objects.js"), images).then(console.log)'
               '.catch(e => { console.error(e); process.exitCode = 1; });')
    (out / "run.cjs").write_text(runner, encoding="utf-8")
    result = run("node", node, "run.cjs")
    if not result.startswith("PASS wasm32 objects"):
        raise RuntimeError(f"No successful test result in {out / 'node.log'}")
    print(result, flush=True)
    browsers = []
    for i, browser in enumerate(args.browser):
        page = out / "run.html"
        html = ('<!doctype html><body>pending<script src="objects.js"></script>'
                '<script src="inputs.js"></script><script>' + DRIVER
                + 'checkObjects(createObjects, images).then(s => {document.body.textContent = '
                'navigator.userAgent + " | " + s;}).catch(e => {document.body.textContent = String(e);});'
                '</script></body>')
        page.write_text(html, encoding="utf-8")
        dom = run(f"browser{i}", executable(browser), "--headless", "--no-first-run",
                  "--disable-background-networking", f"--user-data-dir={out / f'profile{i}'}",
                  "--virtual-time-budget=15000", "--dump-dom", page.as_uri())
        match = re.search(r"<body>([^<]+) \| " + re.escape(result) + r"</body>", dom)
        if not match:
            raise RuntimeError(f"Browser did not match Node. Inspect {out / f'browser{i}.log'}")
        browsers.append(match.group(1))
        print(browsers[-1], result)
    report = dict(target="wasm32", compiler=compiler, node=run("version", node, "--version"),
                  browsers=browsers, result=result, sha256=hashes)
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
