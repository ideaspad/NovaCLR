"""Differential tests for mixed I4/I8 static calls with shared dependencies.

python -B tests/aot/resolver/integer_graph.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Run in an x64 MSVC shell. Add --wasm --packs "C:/Program Files/dotnet/packs" for Node.
"""

import os
from pathlib import Path
import shutil

import group
import verify


HERE = Path(__file__).resolve().parent
PROJECTS = {"Root": ("Left", "Right"), "Left": ("Common",), "Right": ("Common",),
            "Common": ("Tail",), "Tail": ()}
DIRECT = {"Left": ("Step",), "Right": ("Step", "Twist")}
SHARED = {"Left": ("Step", "Enter", "Pass"), "Right": ("Step", "Enter", "Pass"),
          "Common": ("Pivot", "Fold", "Wrap"), "Tail": ("Ratio", "Roll")}
PROFILES = {"direct": DIRECT, "shared": SHARED,
            "partial": {"Left": ("Enter",), "Right": ("Step", "Pass"),
                        "Common": ("Pivot", "Fold"), "Tail": ("Roll",)},
            "none": {name: () for name in SHARED}}


def files(out):
    folder = out / "Root/bin/Release/net10.0"
    return [folder / f"{name}.dll" for name in PROJECTS] + [out / "rows.txt"]


def fixture(out, sources=HERE / "IntegerGraph"):
    for name, refs in PROJECTS.items():
        folder = out / name
        folder.mkdir()
        src = "Side" if name in ("Left", "Right") else name
        shutil.copyfile(sources / f"{src}.cs", folder / f"{src}.cs")
        kind = "Exe" if name == "Root" else "Library"
        references = "".join(f'<ProjectReference Include="../{ref}/{ref}.csproj" />' for ref in refs)
        (folder / f"{name}.csproj").write_text(f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <OutputType>{kind}</OutputType>
    <DisableTransitiveProjectReferences>true</DisableTransitiveProjectReferences>
    <LangVersion>14.0</LangVersion>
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
        if len(fields) == 7:
            rows.append(line)
            continue
        owner, token, name = fields
        if not token.startswith("06") or len(token) != 8 or name in ids[owner]:
            raise ValueError("invalid method identity")
        ids[owner][name] = token
    if len(rows) != 63 or ids["Left"] != ids["Right"] or files(out)[1].read_bytes() == files(out)[2].read_bytes():
        raise ValueError("expected two distinct direct dependencies with equal tokens")
    (out / results).write_text("\n".join(rows) + "\n", encoding="utf-8")
    return ids


def narrow_helper(out, compiler, target, ids, root, helper, direct=False):
    # Keep exercising the original narrow-signature probes. Their bodies
    # are now legal in an integer graph but still outside the wide-only ABI.
    app = files(out)[0]
    inputs = []
    for owner in sorted(DIRECT if direct else SHARED):
        inputs.extend(("--dependency", app.with_name(f"{owner}.dll")))
    token = ids["Root"][root]
    scope = "--wide-group" if direct else "--wide-chain"
    verify.reject(out, compiler, app, target, [scope, token, *inputs])

    helper_id = ids["Left"][helper]
    inputs.insert(inputs.index(app.with_name("Left.dll")) + 1, helper_id)
    dest = out / f"{root}-{target}.cpp"
    verify.run(out, compiler, app, dest, target, "--integer-graph", token, *inputs)
    code = dest.read_text(encoding="utf-8")
    if code.count("static int32_t helper_") != 1 or f"static int32_t helper_{int(helper_id, 16)}_" not in code:
        raise ValueError(f"missing narrow helper {helper} for {root}")


def emit(out, compiler, target):
    app = files(out)[0]
    ids = tokens(out)

    def arguments(selections, reverse=False):
        result = []
        for image in sorted(selections, reverse=reverse):
            result.extend(("--dependency", app.with_name(f"{image}.dll")))
            result.extend(ids[image][name] for name in sorted(selections[image], reverse=reverse))
        return result

    def deny(name, deps, mode="--integer-graph", status=5):
        verify.reject(out, compiler, app, target, [mode, ids["Root"][name], *deps], status)

    direct = arguments({"Left": (), "Right": ()})
    shared = arguments({name: () for name in SHARED})
    deny("Plain", direct, "--wide-group")
    deny("Mixed", direct, "--wide-group")
    deny("First", shared, "--wide-chain")
    deny("Plain", direct[:2])
    deny("Plain", direct[:2] * 2)
    deny("Plain", shared)
    deny("First", direct)
    deny("First", arguments({"Left": (), "Right": (), "Common": ()}))
    deny("First", [*shared, "--dependency", app])
    deny("Plain", arguments({"Left": ("Twist",), "Right": ()}))
    deny("Mixed", arguments({"Left": ("Twist",), "Right": ()}))
    deny("Mixed", arguments({"Left": ("Step", "Step"), "Right": ()}), status=1)
    for name in ("BadInit", "BadGeneric"):
        deny(name, direct)
    narrow_helper(out, compiler, target, ids, "BadNarrow", "Narrow", direct=True)
    for mode, selections in PROFILES.items():
        names = ("Plain", "Mixed") if mode == "direct" else ("First", "Second", "Last")
        roots = [ids["Root"][name] for name in names]
        dest = out / f"{mode}-{target}.cpp"
        verify.run(out, compiler, app, dest, target, "--integer-graph", *roots, *arguments(selections))
        verify.run(out, compiler, app, "reverse.cpp", target, "--integer-graph",
                   *reversed(roots), *arguments(selections, reverse=True))
        if dest.read_bytes() != (out / "reverse.cpp").read_bytes():
            raise ValueError("selection order changed generated output")
        code = dest.read_text(encoding="utf-8")
        if code.count("static int32_t helper_") != sum(map(len, selections.values())):
            raise ValueError("wrong number of generated dependency methods")
        if target == "wasm32":
            native = (out / f"{mode}-native.cpp").read_text(encoding="utf-8")
            if code == native or code != native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,'):
                raise ValueError("target-dependent code outside platform tags")


if __name__ == "__main__":
    group.suite(__doc__, "integer_graph", PROFILES, fixture, emit, files)
