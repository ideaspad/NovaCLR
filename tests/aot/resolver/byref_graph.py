"""Exercise cross-assembly managed reference (byref) AOT graphs (ref/in/out, ldloca/ldarga/ldsflda, ldind/stind).

python -B tests/aot/resolver/byref_graph.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Use an x64 MSVC shell. To also run in Node, append
--wasm --dotnet32 DOTNET_X86_EXE --packs "C:/Program Files/dotnet/packs".
Both .NET hosts need Microsoft.NETCore.App 10.0.14.
"""

import argparse
from collections import Counter
import os
from pathlib import Path
import re
import shutil

import dispatch_wasm as wasm
import group
import integer_graph
import verify


HERE = Path(__file__).resolve().parent
PROJECTS = integer_graph.PROJECTS
ROOTS = ("Alias", "OutDiv", "WideRef", "NarrowRef", "NativeRef")

LEFT_ALL = (
    "Left.SideState..cctor", "Left.Side.AliasPass", "Left.Side.DivRemPass",
    "Left.Side.WideFloatPass", "Left.Side.NarrowPass", "Left.Side.NativePass",
)
RIGHT_ALL = tuple(name.replace("Left.", "Right.") for name in LEFT_ALL)
COMMON_ALL = (
    "CommonState..cctor", "CommonOps.ForwardAlias", "CommonOps.ForwardDivRem",
    "CommonOps.ForwardWideFloat", "CommonOps.ForwardNarrow", "CommonOps.ForwardNative",
)
TAIL_ALL = (
    "TailState..cctor", "TailOps.SwapInt", "TailOps.AliasAdd", "TailOps.TryDivRem",
    "TailOps.AccumWide", "TailOps.NarrowStep", "TailOps.FloatRefStep",
    "TailOps.NativeAccum", "TailOps.ReadOnlyIn",
)

ALL = {
    "Left": LEFT_ALL,
    "Right": RIGHT_ALL,
    "Common": COMMON_ALL,
    "Tail": TAIL_ALL,
}
PROFILES = {
    "byref-all": ALL,
    "byref-mixed": {
        "Left": (
            "Left.SideState..cctor", "Left.Side.AliasPass",
            "Left.Side.WideFloatPass", "Left.Side.NativePass",
        ),
        "Right": (
            "Right.Side.DivRemPass", "Right.Side.NarrowPass",
        ),
        "Common": (
            "CommonOps.ForwardAlias", "CommonOps.ForwardDivRem", "CommonOps.ForwardNarrow",
        ),
        "Tail": (
            "TailState..cctor", "TailOps.SwapInt", "TailOps.TryDivRem",
            "TailOps.AccumWide", "TailOps.FloatRefStep", "TailOps.ReadOnlyIn",
        ),
    },
    "byref-none": {owner: () for owner in ALL},
}


def files(out):
    folder = out / "Root/bin/Release/net10.0"
    return [folder / f"{name}.dll" for name in PROJECTS] + [out / "rows.txt"]


def files32(out):
    return files(out)[:-1] + [out / "rows32.txt"]


def fixture(out, sources=HERE / "ByRefGraph"):
    for name, refs in PROJECTS.items():
        folder = out / name
        folder.mkdir()
        src = "Side" if name in ("Left", "Right") else name
        shutil.copyfile(sources / f"{src}.cs", folder / f"{src}.cs")
        kind = "Exe" if name == "Root" else "Library"
        unsafe = "<AllowUnsafeBlocks>true</AllowUnsafeBlocks>" if name in ("Left", "Right") else ""
        references = "".join(f'<ProjectReference Include="../{ref}/{ref}.csproj" />' for ref in refs)
        (folder / f"{name}.csproj").write_text(f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <OutputType>{kind}</OutputType>
    <DisableTransitiveProjectReferences>true</DisableTransitiveProjectReferences>
    <LangVersion>14.0</LangVersion>
    <Nullable>enable</Nullable>
    {unsafe}
    <DefineConstants>$(DefineConstants);{name.upper()}</DefineConstants>
    <PathMap>$(MSBuildProjectDirectory)=/_/{name}</PathMap>
    <Deterministic>true</Deterministic>
  </PropertyGroup>
  <ItemGroup>{references}</ItemGroup>
</Project>
""", encoding="utf-8")
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    verify.run(out, "dotnet", "--version", env=env)
    verify.run(out, "dotnet", "build", "Root/Root.csproj", "-c", "Release", "-m:1",
               "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", env=env)
    data = verify.run(out, "dotnet", "--fx-version", "10.0.14", files(out)[0], env=env, capture=True)
    (out / "oracle.txt").write_bytes(data)


def tokens(out, oracle="oracle.txt", results="rows.txt"):
    ids = {name: {} for name in PROJECTS}
    rows = []
    for line in (out / oracle).read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if fields and fields[0] == "STEP":
            if len(fields) != 6:
                raise ValueError(f"invalid step row: {line}")
            rows.append(" ".join(fields[1:]))
            continue
        owner, token, name = fields
        if not token.startswith("06") or len(token) != 8 or name in ids[owner]:
            raise ValueError(f"invalid method identity: {line}")
        ids[owner][name] = token
    norm_left = {k.replace("Left.", "SideNS."): v for k, v in ids["Left"].items()}
    norm_right = {k.replace("Right.", "SideNS."): v for k, v in ids["Right"].items()}
    if len(rows) != 27 or norm_left != norm_right or files(out)[1].read_bytes() == files(out)[2].read_bytes():
        raise ValueError("expected 27 scenario steps and distinct Left/Right DLLs with equal tokens")
    (out / results).write_text("\n".join(rows) + "\n", encoding="utf-8")
    return ids


def reference32(out, dotnet32):
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    data = verify.run(out, dotnet32, "--fx-version", "10.0.14", files(out)[0], "--reference32",
                      env=env, capture=True)
    (out / "oracle32.txt").write_bytes(data)
    rows32 = []
    for line in data.decode("utf-8").splitlines():
        fields = line.split()
        if fields and fields[0] == "STEP" and len(fields) == 6:
            rows32.append(" ".join(fields[1:]))
        else:
            raise ValueError(f"unexpected reference32 row: {line}")
    rows64 = (out / "rows.txt").read_text(encoding="utf-8").splitlines()
    if len(rows32) != 27 or len(rows64) != 27:
        raise ValueError("expected 27 reference32 steps")
    diffs = sum(a != b for a, b in zip(rows64, rows32))
    if diffs != 5:
        raise ValueError(f"expected 5 32/64-bit native-width diffs, saw {diffs}")
    (out / "rows32.txt").write_text("\n".join(rows32) + "\n", encoding="utf-8")


def emit(out, compiler, target):
    ids = tokens(out)
    app = files(out)[0]

    def deps(profile, reverse=False):
        args = []
        for name in sorted(profile, reverse=reverse):
            args.extend(("--dependency", app.with_name(f"{name}.dll")))
            args.extend(ids[name][method] for method in sorted(profile[name], reverse=reverse))
        return args

    def deny(name, options, scope="--byref-graph", status=5):
        verify.reject(out, compiler, app, target, [scope, ids["Root"][f"Root.{name}"], *options], status)

    inputs = deps(PROFILES["byref-none"])
    # Public ABI / AOT root entry must reject non-i32 return types.
    for name in ("UnsignedRoot", "FloatRoot"):
        deny(name, inputs, status=1)
    # Escaping ref return, raw unmanaged pointer, and ref object must be rejected.
    for name in ("BadEscapeRoot", "BadPointerRoot", "BadObjRefRoot"):
        deny(name, inputs, status=5)
    # Legacy scopes must keep rejecting ByRefGraph roots.
    for root in ROOTS:
        deny(root, inputs, "--static-graph")
        deny(root, inputs, "--float-graph")
        deny(root, inputs, "--integer-graph")
        deny(root, inputs, "--wide-chain")
    # Missing dependency or unreachable/disallowed helper selection must be rejected.
    deny("Alias", inputs[:-2])
    deny("Alias", [*inputs, ids["Left"]["Left.Side.EscapeRef"]])
    deny("Alias", deps({**PROFILES["byref-none"], "Right": ("Right.Side.RawPointer",)}))
    deny("Alias", deps({**PROFILES["byref-none"], "Left": ("Left.Side.DerefPtr",)}))
    deny("Alias", deps({**PROFILES["byref-none"], "Right": ("Right.Side.BadRefObject",)}))

    roots = [ids["Root"][f"Root.{name}"] for name in ROOTS]
    for mode, selection in PROFILES.items():
        dest = out / f"{mode}-{target}.cpp"
        verify.run(out, compiler, app, dest, target, "--byref-graph", *roots, *deps(selection))
        verify.run(out, compiler, app, "reverse.cpp", target, "--byref-graph",
                   *reversed(roots), *deps(selection, reverse=True))
        if dest.read_bytes() != (out / "reverse.cpp").read_bytes():
            raise ValueError("order-dependent byref helper selection")
        code = dest.read_text(encoding="utf-8")
        if code.count("static int32_t helper_") != sum(map(len, selection.values())):
            raise ValueError("incorrect byref helper selection")
        if "f.addr_local(" not in code or "f.addr_static(" not in code:
            raise ValueError("expected generated Frame::addr_local and Frame::addr_static calls")
        if mode != "byref-none" and ("f.load_ind(" not in code or "f.store_ind(" not in code):
            raise ValueError("expected generated Frame::load_ind and Frame::store_ind calls")
        if target == "wasm32":
            native = (out / f"{mode}-native.cpp").read_text(encoding="utf-8")
            expected = native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,')
            if code != expected or code == native:
                raise ValueError("the generator folded native width into shared byref bodies")


def check_byref_wat(out, name, source):
    boundaries = (
        ("static_field", "f.static_field(", "(call $novaclr::interp::Frame::static_field"),
        ("addr_local", "f.addr_local(", "(call $novaclr::interp::Frame::addr_local"),
        ("addr_static", "f.addr_static(", "(call $novaclr::interp::Frame::addr_static"),
        ("load_ind", "f.load_ind(", "(call $novaclr::interp::Frame::load_ind"),
        ("store_ind", "f.store_ind(", "(call $novaclr::interp::Frame::store_ind"),
    )
    src_text = source.read_text(encoding="utf-8")
    wat = (out / f"{name}.wat").read_text(encoding="utf-8")
    totals = {}
    for label, cpp_pat, wat_pat in boundaries:
        expected = Counter()
        for symbol, body in re.findall(r"static int32_t ((?:entry|helper)_\d+(?:_d\d+)?)\(.*?\{(.*?)\n\}",
                                       src_text, re.DOTALL):
            expected[symbol] = body.count(cpp_pat)
        actual = Counter()
        for block in wat.split("\n (func ")[1:]:
            match = re.match(r"\$novaclr::aot::((?:entry|helper)_\d+(?:_d\d+)?)\\28", block)
            if match:
                actual[match.group(1)] = block.count(wat_pat)
        if actual != expected:
            raise ValueError(f"{label} WAT mismatch in {name}: actual={actual} expected={expected}")
        totals[label] = sum(actual.values())
    if totals["addr_local"] == 0 or totals["addr_static"] == 0:
        raise ValueError(f"missing byref address calls in {name}: {totals}")
    if name != "byref-none" and (totals["load_ind"] == 0 or totals["store_ind"] == 0):
        raise ValueError(f"missing byref indirection calls in {name}: {totals}")
    print(name, "Wasm byref boundary calls", totals, flush=True)


def node_runs(out, env, node, cxx, objects, disassemble, profiles=PROFILES):
    group.node_runs(out, env, node, cxx, objects, disassemble, "byref_graph", profiles, files32)
    for mode in profiles:
        check_byref_wat(out, mode, out / f"{mode}-wasm32.cpp")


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
    fixture(out, Path(__file__).resolve().parent / "ByRefGraph")
    emit(out, tools / "novaclr_aotc.exe", "native")
    group.native(root, tools, out, [lib], "byref_graph", PROFILES, files)
    if args.wasm:
        reference32(out, args.dotnet32.resolve())
        emit(out, tools / "novaclr_aotc.exe", "wasm32")
        env, node, cxx, disassemble = wasm.tools(root, args.packs)
        wasm.command(env, out, *cxx, "--version")
        wasm.command(env, out, node, "--version")
        cxx = [*cxx, "-std=c++17", "-fexceptions", "-O1", "-g2", "-Wall", "-Wextra", "-Werror",
               "-I", root / "src", "-I", root / "docs/contracts"]
        objects = wasm.build(out, env, cxx, [root / f"src/{name}.cpp" for name in wasm.SOURCES])
        node_runs(out, env, node, cxx, objects, disassemble, PROFILES)


if __name__ == "__main__":
    main()
