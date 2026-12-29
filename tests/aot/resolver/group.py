"""Run direct, independent wide dependencies in a single generated root.

python -B tests/aot/resolver/group.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Add --wasm --packs "C:/Program Files/dotnet/packs" to run the same inputs in Node.
"""

import argparse
import hashlib
import os
from pathlib import Path
import shutil

import dispatch_wasm as wasm
import verify


HERE = Path(__file__).resolve().parent
ROOTS = ("Couple", "Reverse", "Product", "Choose")
PROFILES = {
    "all": (("Unsigned", "Divide", "Seed", "Shift", "Fold", "Reduce"),
            ("Multiply", "Divide", "Seed", "Shift", "Fold", "Reduce")),
    "some": (("Unsigned", "Divide", "Seed", "Fold"), ("Multiply", "Shift", "Reduce")),
    "none": ((), ()),
}


def files(out):
    folder = out / "Group/bin/Release/net10.0"
    return [folder / name for name in ("Group.dll", "Remote.dll", "Twin.dll")] + [out / "rows.txt"]


def fixture(out):
    for name in ("Local.cs", "Remote/Remote.cs", "Remote/Remote.csproj", "Twin/Twin.csproj", "Group/Group.csproj"):
        (out / name).parent.mkdir(exist_ok=True)
        shutil.copyfile(HERE / name, out / name)
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    verify.run(out, "dotnet", "--version", env=env)
    verify.run(out, "dotnet", "build", "Group/Group.csproj", "-c", "Release", "-m:1",
               "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", env=env)
    data = verify.run(out, "dotnet", "--fx-version", "10.0.14", files(out)[0], "--wide-group",
                      env=env, capture=True)
    (out / "group.txt").write_bytes(data)


def tokens(out):
    ids = {"token": {}, "Remote": {}, "Twin": {}}
    rows = []
    for line in (out / "group.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if len(fields) == 6:
            rows.append(line)
            continue
        scope, token, name = fields
        if name in ids[scope] or not token.startswith("06") or len(token) != 8:
            raise ValueError("invalid method row")
        ids[scope][name] = token
    if (len(rows) != 50 or ids["Remote"] != ids["Twin"] or
            files(out)[1].read_bytes() == files(out)[2].read_bytes()):
        raise ValueError("expected equal tokens in distinct loads")
    (out / "rows.txt").write_text("\n".join(rows) + "\n", encoding="utf-8")
    return ids


def emit(out, compiler, target):
    app, remote, twin, _ = files(out)
    ids = tokens(out)
    roots = [ids["token"][name] for name in ROOTS]
    prefix = ["--wide-group", *roots]
    first = ["--dependency", remote]
    second = ["--dependency", twin]

    def deny(args, status=5):
        verify.reject(out, compiler, app, target, args, status)

    deny(["--wide-bridge", remote, *roots])
    deny(["--wide-bridge", twin, *roots])
    deny([*prefix, *first])
    deny([*prefix, *first, *first])
    deny([*prefix, *first, "--dependency", app])
    deny(["--wide-group", ids["token"]["NoInput"], *first, *second])
    # The same RID is reachable in the other image only.
    deny([*prefix, *first, ids["Remote"]["Multiply"], *second])
    deny([*prefix, *first, *second, ids["Twin"]["Unsigned"]])
    deny([*prefix, *first, ids["Remote"]["Bump"], *second])
    deny([*prefix, *first, ids["Remote"]["Seed"], ids["Remote"]["Seed"], *second], 1)
    deny([*prefix, *first, "--dependency"], 1)
    deny(["--wide-group", *first, *second], 2)
    deny([*prefix, "--wide-helpers", ids["Remote"]["Seed"]], 2)
    for mode, (left, right) in PROFILES.items():
        a = [*first, *(ids["Remote"][name] for name in left)]
        b = [*second, *(ids["Twin"][name] for name in right)]
        dest = out / f"{mode}-{target}.cpp"
        verify.run(out, compiler, app, dest, target, *prefix, *a, *b)
        verify.run(out, compiler, app, "reverse.cpp", target, "--wide-group", *reversed(roots), *b, *a)
        if dest.read_bytes() != (out / "reverse.cpp").read_bytes():
            raise ValueError("root or dependency order changed generated output")
        code = dest.read_text(encoding="utf-8")
        if code.count("static int32_t helper_") != len(left) + len(right):
            raise ValueError("lost or unauthorized native helper")
        if target == "wasm32":
            native = (out / f"{mode}-native.cpp").read_text(encoding="utf-8")
            if code == native or code != native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,'):
                raise ValueError("target-dependent code outside platform tags")


def native(root, tools, out, libraries, host="group", profiles=PROFILES, inputs=files):
    flags = ["cl.exe", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/MD", "/O2", "/W4", "/WX",
             "/DNDEBUG", "/bigobj", f"/I{root / 'src'}", f"/I{root / 'docs/contracts'}"]
    verify.run(out, *flags, "/c", HERE / f"{host}.cpp", f"/Fo{host}.obj")
    for mode in profiles:
        exe = out / f"{mode}.exe"
        verify.run(out, *flags, f"{mode}-native.cpp", f"{host}.obj", tools / "novaclr_aot_bridge.lib",
                   *libraries, f"/Fe:{exe}")
        verify.run(out, exe, *inputs(out), mode)


def node_runs(out, env, node, cxx, objects, disassemble, host="group", profiles=PROFILES, inputs=files):
    args = [arg for file in inputs(out) for arg in ("--embed-file", f"{file}@/{file.name}")]
    flags = ["-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH", "-sASSERTIONS=1", "-sSTACK_SIZE=2097152"]
    harness = wasm.build(out, env, cxx, [HERE / f"{host}.cpp"])
    for mode in profiles:
        source = out / f"{mode}-wasm32.cpp"
        package = wasm.build(out, env, cxx, [source])
        wasm.command(env, out, *cxx, *flags, *args, *package, *harness, *objects, "-o", f"{mode}.js")
        wasm.command(env, out, node, f"{mode}.js", *(f"/{file.name}" for file in inputs(out)), mode)
        wasm.check_entries(out, mode, [source], env, disassemble)


def suite(description, host, profiles, build_fixture, generate, inputs):
    parser = argparse.ArgumentParser(description=description)
    for name in ("root", "tools", "lib", "out"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--wasm", action="store_true")
    parser.add_argument("--packs", type=Path)
    args = parser.parse_args()
    root, tools, lib, out = (path.resolve() for path in (args.root, args.tools, args.lib, args.out))
    out.mkdir(parents=True)
    os.environ.update(TEMP=str(out), TMP=str(out))
    build_fixture(out)
    for target in ("native", "wasm32"):
        generate(out, tools / "novaclr_aotc.exe", target)
    native(root, tools, out, [lib], host, profiles, inputs)
    if args.wasm:
        env, node, cxx, disassemble = wasm.tools(root, args.packs)
        wasm.command(env, out, *cxx, "--version")
        wasm.command(env, out, node, "--version")
        cxx = [*cxx, "-std=c++17", "-fexceptions", "-O1", "-g2", "-Wall", "-Wextra", "-Werror",
               "-I", root / "src", "-I", root / "docs/contracts"]
        objects = wasm.build(out, env, cxx, [root / f"src/{name}.cpp" for name in wasm.SOURCES])
        node_runs(out, env, node, cxx, objects, disassemble, host, profiles, inputs)
    for path in inputs(out):
        print(hashlib.sha256(path.read_bytes()).hexdigest(), path, flush=True)


def main():
    suite(__doc__, "group", PROFILES, fixture, emit, files)


if __name__ == "__main__":
    main()
