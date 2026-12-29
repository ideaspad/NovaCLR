"""Build and inspect the three existing DHE layouts for the nested fixture."""

import os
from pathlib import Path
import shutil
import subprocess
import sys

from verify_width import MODES, wasm_edges

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tests/aot"))
sys.path.insert(0, str(ROOT / "tests/dhe/legacy"))

import generate
import verify
import verify_x64
import wasm

COMMON = (ROOT / "src/vm/routing/session.cpp", ROOT / "tools/dhe/analyze.cpp")
HOST = HERE / "nested.cpp"
NAMES = ("/BASE.dll", "/MOVE.dll", "/EDIT.dll", "/REBIND.dll", "/inputs.txt")


def runner(out, **extra):
    env = os.environ.copy()
    env.update(TEMP=str(out), TMP=str(out), EMCC_CORES="1", BINARYEN_CORES="1", **extra)

    def run(*command):
        print(subprocess.list2cmdline(command), flush=True)
        done = subprocess.run(command, cwd=out, env=env, stdout=subprocess.PIPE, timeout=900)
        text = done.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
        if done.returncode:
            print(text)
            done.check_returncode()
        return text

    return run


def emit(tool, files, target, out):
    src = out / "stable.cpp"
    runner(out)(tool, files[0], src, target)
    text = src.read_text(encoding="utf-8")
    entries = dict(generate.ENTRY.findall(text))
    for token, pc in ((0x06000001, 5), (0x06000002, 21)):
        body = entries[str(token)]
        call = f"f.call({pc})"
        if (body.count("sizeof(void*)") != 1 or body.count(call) != 1 or
                not body.index("wide_integer") < body.index(call) < body.rindex("wide_integer")):
            raise ValueError(("expected wide operations across call", token))
    for token in (0x06000003, 0x06000004):
        if entries[str(token)].count("interp::divide(") != 1:
            raise ValueError(("expected signed division", token))
    for mode in ("direct", "inline"):
        generated = generate.generate(text, mode)
        (out / (mode + ".cpp")).write_text(generated, encoding="utf-8")


def native(tools, library, files, out):
    run = runner(out)
    flags = ["/nologo", "/std:c++17", "/utf-8", "/W4", "/WX", "/O2", "/Ob2", "/GL", "/EHsc",
             "/MD", "/bigobj", "/permissive-", "/I" + str(ROOT / "src"), "/I" + str(ROOT / "tools")]
    run("cl", *flags, "/c", *COMMON, HOST)
    run("cl", *flags, "/c", "/DNESTED_LEGACY", "/Focounters.obj", HOST)
    for mode in MODES:
        source = out / (mode + ".cpp")
        exe = out / (mode + ".exe")
        link_map = out / (mode + ".map")
        host = "nested.obj" if mode == "stable" else "counters.obj"
        run("cl", *flags, source, "session.obj", "analyze.obj", host,
            tools / "novaclr_aot_bridge.lib", library, "/Fe" + exe.name,
            "/link", "/LTCG", "/INCREMENTAL:NO", "/OPT:NOICF", "/MAP:" + link_map.name)
        if mode == "stable":
            listing = run("dumpbin", "/nologo", "/disasm:nobytes", exe)
            (out / "stable.asm").write_text(listing, encoding="utf-8")
            verify_x64.verify(source.read_text(encoding="utf-8"),
                              link_map.read_text(encoding="utf-8", errors="replace"), listing)
        else:
            report = verify.verify("dumpbin", exe, mode)
            (out / (mode + ".edges")).write_text(report + "\n", encoding="utf-8")
        (out / (mode + ".txt")).write_text(run(exe, *files, mode), encoding="ascii")


def wasm32(files, out):
    def pack(part):
        name = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
        return Path(os.environ["ProgramFiles"]) / "dotnet/packs" / name / "10.0.14/tools"

    node = shutil.which("node")
    if not node:
        raise RuntimeError("Node required")
    sdk = pack("Sdk")
    run = runner(out, DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
                 DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk), DOTNET_EMSCRIPTEN_NODE_JS=node,
                 EM_CACHE=str(pack("Cache") / "emscripten/cache"))
    em = [pack("Python") / "python.exe", sdk / "emscripten/em++.py"]
    print(run(*em, "--version"), run(node, "--version"))
    em += ["-std=c++17", "-fexceptions", "-O2", "-g2", "-Wall", "-Wextra", "-Werror",
           "-I", ROOT / "src", "-I", ROOT / "tools"]
    sources = [ROOT / p for p in wasm.SOURCES if p != "tests/aot/bridge_test.cpp"] + list(COMMON)
    run(*em, "-c", *sources, HOST)
    run(*em, "-c", "-DNESTED_LEGACY", HOST, "-o", "counters.o")
    embedded = []
    for path, name in zip(files, NAMES, strict=True):
        embedded += ["--embed-file", f"{path}@{name}"]
    for mode in MODES:
        source = out / (mode + ".cpp")
        js = out / (mode + ".js")
        binary = out / (mode + ".wasm")
        listing = out / (mode + ".wat")
        host = "nested.o" if mode == "stable" else "counters.o"
        run(*em, "-sENVIRONMENT=node", "-sSTACK_OVERFLOW_CHECK=2", "-sALLOW_MEMORY_GROWTH",
            *embedded, source, *(p.stem + ".o" for p in sources), host, "-o", js)
        run(sdk / "bin/wasm-dis.exe", binary, "-o", listing)
        wat = listing.read_text(encoding="utf-8")
        if mode == "stable":
            wasm.verify_module(source.read_text(encoding="utf-8"), wat, js.read_text(encoding="utf-8"))
        else:
            wasm_edges(wat, mode)
        (out / (mode + ".txt")).write_text(run(node, js, *NAMES, mode), encoding="ascii")
