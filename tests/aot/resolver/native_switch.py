"""Test native-sized switch selectors against .NET hosts of matching width.

python -B tests/aot/resolver/native_switch.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Use an x64 MSVC shell. To also run in Node, append
--wasm --dotnet32 DOTNET_X86_EXE --packs "C:/Program Files/dotnet/packs".
Both .NET hosts need Microsoft.NETCore.App 10.0.14.
"""

import argparse
import os
from pathlib import Path

import dispatch_wasm as wasm
import group
import integer_graph
import switch_graph
import verify


PROFILES = {key.replace("switch-", "native-"): value for key, value in switch_graph.PROFILES.items()}


def emit(out, compiler, target, profiles=PROFILES):
    switch_graph.emit(out, compiler, target, profiles)
    if target == "wasm32":
        for mode in profiles:
            native = (out / f"{mode}-native.cpp").read_text(encoding="utf-8")
            generated = (out / f"{mode}-wasm32.cpp").read_text(encoding="utf-8")
            expected = native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,')
            if generated != expected or generated == native:
                raise ValueError("the generator folded native width into the shared method bodies")


def files32(out):
    return [*integer_graph.files(out)[:-1], out / "rows32.txt"]


def reference32(out, dotnet32, width_sensitive=switch_graph.ROOTS):
    # Run the same AnyCPU DLLs without recompilation. Main verifies the
    # process width before reporting any tokens or expected return values.
    app = integer_graph.files(out)[0]
    env = os.environ.copy()
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    data = verify.run(out, dotnet32, "--fx-version", "10.0.14", app, "--reference32", env=env, capture=True)
    (out / "oracle32.txt").write_bytes(data)
    if integer_graph.tokens(out, "oracle32.txt", "rows32.txt") != integer_graph.tokens(out):
        raise ValueError("reference hosts reported different MethodDef identities")

    def rows(path):
        return [line.split() for line in path.read_text(encoding="utf-8").splitlines()]

    x64, x86 = rows(out / "rows.txt"), rows(out / "rows32.txt")
    if any(a[:2] != b[:2] for a, b in zip(x64, x86)):
        raise ValueError("reference hosts ran different inputs")
    for i, name in enumerate(switch_graph.ROOTS, 2):
        differs = any(a[i] != b[i] for a, b in zip(x64, x86))
        if len({row[i] for row in x86}) < 2 or differs != (name in width_sensitive):
            raise ValueError(f"unexpected width-sensitive outcomes for {name}")
    differences = sum(x != y for a, b in zip(x64, x86) for x, y in zip(a[2:], b[2:]))
    print("Native switch reference width differences", differences, flush=True)


def suite(description, sources, profiles, generate, width_sensitive):
    parser = argparse.ArgumentParser(description=description)
    for name in ("root", "tools", "lib", "out"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--wasm", action="store_true")
    parser.add_argument("--dotnet32", type=Path)
    parser.add_argument("--packs", type=Path)
    args = parser.parse_args()
    if args.wasm and not args.dotnet32:
        parser.error("--wasm requires --dotnet32 pointing to the x86 .NET host")
    root, tools, lib, out = (p.resolve() for p in (args.root, args.tools, args.lib, args.out))
    out.mkdir(parents=True)
    os.environ.update(TEMP=str(out), TMP=str(out))
    integer_graph.fixture(out, Path(__file__).resolve().parent / sources)
    generate(out, tools / "novaclr_aotc.exe", "native")
    group.native(root, tools, out, [lib], "integer_graph", profiles, integer_graph.files)
    if args.wasm:
        reference32(out, args.dotnet32.resolve(), width_sensitive)
        generate(out, tools / "novaclr_aotc.exe", "wasm32")
        env, node, cxx, disassemble = wasm.tools(root, args.packs)
        wasm.command(env, out, *cxx, "--version")
        wasm.command(env, out, node, "--version")
        cxx = [*cxx, "-std=c++17", "-fexceptions", "-O1", "-g2", "-Wall", "-Wextra", "-Werror",
               "-I", root / "src", "-I", root / "docs/contracts"]
        objects = wasm.build(out, env, cxx, [root / f"src/{name}.cpp" for name in wasm.SOURCES])
        group.node_runs(out, env, node, cxx, objects, disassemble, "integer_graph", profiles, files32)


def main():
    suite(__doc__, "NativeSwitch", PROFILES, emit, switch_graph.ROOTS)


if __name__ == "__main__":
    main()
