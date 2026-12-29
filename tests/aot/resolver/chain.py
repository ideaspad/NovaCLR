"""Run A to B to C wide dependencies with independently selected B and C helpers.

python -B tests/aot/resolver/chain.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Add --wasm --packs "C:/Program Files/dotnet/packs" to run the same inputs in Node.
"""

import os
from pathlib import Path
import shutil

import group
import verify


HERE = Path(__file__).resolve().parent
ROOTS = ("RunTail", "RunMiddle", "RunReduce", "RunPair", "RunChoice")
MIDDLE = ("Divide", "Multiply", "Seed", "Through", "Layer", "Salted", "Scale", "Pick")
LEAF = ("Divide", "Unsigned", "Seed", "Shift", "Reduce")
PROFILES = {"all": (MIDDLE, LEAF), "middle": (MIDDLE, ()), "leaf": ((), LEAF), "none": ((), ())}


def files(out):
    folder = out / "Chain/bin/Release/net10.0"
    return [folder / name for name in ("Chain.dll", "Middle.dll", "Twin.dll")] + [out / "rows.txt"]


def fixture(out):
    for name in ("Local.cs", "Remote/Remote.cs", "Middle/Middle.csproj", "Twin/Twin.csproj", "Chain/Chain.csproj"):
        (out / name).parent.mkdir(exist_ok=True)
        shutil.copyfile(HERE / name, out / name)
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    verify.run(out, "dotnet", "--version", env=env)
    verify.run(out, "dotnet", "build", "Chain/Chain.csproj", "-c", "Release", "-m:1",
               "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", env=env)
    data = verify.run(out, "dotnet", "--fx-version", "10.0.14", files(out)[0], "--wide-chain",
                      env=env, capture=True)
    (out / "chain.txt").write_bytes(data)


def tokens(out):
    ids = {"token": {}, "Middle": {}, "Twin": {}}
    rows = []
    for line in (out / "chain.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if len(fields) == 7:
            rows.append(line)
            continue
        scope, token, name = fields
        if name in ids[scope] or not token.startswith("06") or len(token) != 8:
            raise ValueError("invalid method row")
        ids[scope][name] = token
    if (len(rows) != 50 or ids["Middle"]["Divide"] != ids["Twin"]["Divide"] or
            files(out)[1].read_bytes() == files(out)[2].read_bytes()):
        raise ValueError("expected equal tokens in distinct loads")
    (out / "rows.txt").write_text("\n".join(rows) + "\n", encoding="utf-8")
    return ids


def emit(out, compiler, target):
    app, middle, twin, _ = files(out)
    ids = tokens(out)
    roots = [ids["token"][name] for name in ROOTS]
    prefix = ["--wide-chain", *roots]
    first = ["--dependency", middle]
    second = ["--dependency", twin]

    def deny(args, status=5):
        verify.reject(out, compiler, app, target, args, status)

    deny(["--wide-group", *roots, *first, *second])
    deny(["--wide-bridge", middle, *roots])
    deny([*prefix, *first])
    deny([*prefix, *first, *first])
    deny([*prefix, *first, "--dependency", app])
    for invalid in ("NoInput", "BadLeaf", "GenericLeaf"):
        deny(["--wide-chain", ids["token"][invalid], *first, *second])
    # An equal MethodDef token in another image is never a selection.
    deny([*prefix, *first, ids["Middle"]["Unsigned"], *second])
    deny([*prefix, *first, *second, ids["Twin"]["Multiply"]])
    deny([*prefix, *first, ids["Middle"]["Bump"], *second])
    deny([*prefix, *first, ids["Middle"]["Seed"], ids["Middle"]["Seed"], *second], 1)
    deny([*prefix, *first, "--dependency"], 1)
    deny(["--wide-chain", *first, *second], 2)
    deny([*prefix, "--wide-helpers", ids["Middle"]["Seed"]], 2)
    for mode, (left, right) in PROFILES.items():
        a = [*first, *(ids["Middle"][name] for name in left)]
        b = [*second, *(ids["Twin"][name] for name in right)]
        dest = out / f"{mode}-{target}.cpp"
        verify.run(out, compiler, app, dest, target, *prefix, *a, *b)
        verify.run(out, compiler, app, "reverse.cpp", target, "--wide-chain", *reversed(roots), *b, *a)
        if dest.read_bytes() != (out / "reverse.cpp").read_bytes():
            raise ValueError("root or dependency order changed generated output")
        code = dest.read_text(encoding="utf-8")
        if code.count("static int32_t helper_") != len(left) + len(right):
            raise ValueError("lost or unauthorized native helper")
        if target == "wasm32":
            native = (out / f"{mode}-native.cpp").read_text(encoding="utf-8")
            if code == native or code != native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,'):
                raise ValueError("target-dependent code outside platform tags")


if __name__ == "__main__":
    group.suite(__doc__, "chain", PROFILES, fixture, emit, files)
