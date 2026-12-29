"""Exercise cross-assembly IEEE-754 Single (R4) and Double (R8) AOT graphs.

python -B tests/aot/resolver/float_graph.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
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
import native_switch
import verify


ROOTS = ("Route", "Wide", "Local", "Guard", "Choose")
ALL = {
    "Left": ("SingleOp", "DoubleOp", "Compare", "NativeCast"),
    "Right": ("SingleOp", "DoubleOp", "Compare", "NativeCast"),
    "Common": ("SingleFlow", "DoubleFlow", "Compare", "NativeNarrow"),
    "Tail": ("SingleCore", "DoubleCore", "Unordered", "PackNative"),
}
PROFILES = {
    "float-all": ALL,
    "float-mixed": {
        "Left": ("DoubleOp", "Compare", "NativeCast"),
        "Right": ("SingleOp",),
        "Common": ("SingleFlow", "NativeNarrow"),
        "Tail": ("DoubleCore", "Unordered"),
    },
    "float-none": {owner: () for owner in ALL},
}


def emit(out, compiler, target):
    ids = integer_graph.tokens(out)
    app = integer_graph.files(out)[0]

    def deps(profile, reverse=False):
        args = []
        for name in sorted(profile, reverse=reverse):
            args.extend(("--dependency", app.with_name(f"{name}.dll")))
            args.extend(ids[name][method] for method in sorted(profile[name], reverse=reverse))
        return args

    def deny(name, options, scope="--float-graph", status=5):
        verify.reject(out, compiler, app, target, [scope, ids["Root"][name], *options], status)

    inputs = deps(PROFILES["float-none"])
    # Public ABI / AOT root entry must still reject non-i32 return types.
    for name in ("Unsigned", "FloatRoot", "DoubleRoot", "Hidden"):
        deny(name, inputs, status=1)
    # Reference types remain rejected even under --float-graph.
    deny("BadObject", inputs, status=5)
    # Legacy scopes (--integer-graph, --wide-chain, --wide-group) must keep rejecting R4/R8.
    for root in ROOTS:
        deny(root, inputs, "--integer-graph")
        deny(root, inputs, "--wide-chain")
    deny("Route", inputs[:-2])
    deny("Route", deps({**PROFILES["float-none"], "Right": ("DoubleOp",)}))
    deny("Route", [*inputs, ids["Left"]["Obj"]])

    roots = [ids["Root"][name] for name in ROOTS]
    for mode, selection in PROFILES.items():
        dest = out / f"{mode}-{target}.cpp"
        verify.run(out, compiler, app, dest, target, "--float-graph", *roots, *deps(selection))
        verify.run(out, compiler, app, "reverse.cpp", target, "--float-graph",
                   *reversed(roots), *deps(selection, reverse=True))
        if dest.read_bytes() != (out / "reverse.cpp").read_bytes():
            raise ValueError("order-dependent float helper selection")
        code = dest.read_text(encoding="utf-8")
        if code.count("static int32_t helper_") != sum(map(len, selection.values())):
            raise ValueError("incorrect float helper selection")
        if target == "wasm32":
            native = (out / f"{mode}-native.cpp").read_text(encoding="utf-8")
            expected = native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,')
            if code != expected or code == native:
                raise ValueError("the generator folded native width into the shared float bodies")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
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
    integer_graph.fixture(out, Path(__file__).resolve().parent / "FloatGraph")
    emit(out, tools / "novaclr_aotc.exe", "native")
    group.native(root, tools, out, [lib], "float_graph", PROFILES, integer_graph.files)
    if args.wasm:
        native_switch.reference32(out, args.dotnet32.resolve(), ("Choose",))
        emit(out, tools / "novaclr_aotc.exe", "wasm32")
        env, node, cxx, disassemble = wasm.tools(root, args.packs)
        wasm.command(env, out, *cxx, "--version")
        wasm.command(env, out, node, "--version")
        cxx = [*cxx, "-std=c++17", "-fexceptions", "-O1", "-g2", "-Wall", "-Wextra", "-Werror",
               "-I", root / "src", "-I", root / "docs/contracts"]
        objects = wasm.build(out, env, cxx, [root / f"src/{name}.cpp" for name in wasm.SOURCES])
        group.node_runs(out, env, node, cxx, objects, disassemble, "float_graph", PROFILES, native_switch.files32)


if __name__ == "__main__":
    main()
