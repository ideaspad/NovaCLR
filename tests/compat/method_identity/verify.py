"""Check cross-module overload selection against a separate .NET 10 reflection process."""

import argparse
from collections import Counter
import difflib
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
WASM_UNITS = (
    "base/sha256", "metadata/pe", "metadata/tables", "metadata/image",
    "metadata/signature", "metadata/assembly_refs", "metadata/type_spec",
    "metadata/generic_constraints", "metadata/linked_generic", "metadata/method_identity",
)
VARIANTS = ("normal", "reordered", "changed", "forwarded")
MISSING = {
    "RightItem", "Unsigned", "Cube", "UnsignedPointer", "UnmanagedFunction",
    "RightHolder", "RightArray", "RightFirst", "ReadOnly", "Instance",
}


def require(predicate: bool, reason: str) -> None:
    if not predicate:
        raise RuntimeError(reason)


def check_coverage(expected: dict[str, list[str]]) -> None:
    """Fail if a compiler or fixture change silently removed a tested distinction."""
    groups = {key: [line.split() for line in lines] for key, lines in expected.items()}
    normal = groups["normal"]
    counts = Counter(row[0] for row in normal)
    require(len(normal) == 35 and len(counts) == 34 and counts["Repeated"] == 2, "call coverage")
    require(len({row[8] for row in normal}) == 32, "declaration coverage")
    targets = {row[0]: row[5:] for row in normal}
    repeated = [row for row in normal if row[0] == "Repeated"]
    require([int(row[2]) for row in repeated] == [1, 7] and repeated[0][3:] == repeated[1][3:]
            and targets["Signed"] == targets["Repeated"], "repeated MemberRef")
    require(targets["ClosedInt"][:4] == targets["ClosedText"][:4]
            and targets["ClosedInt"][4:] != targets["ClosedText"][4:], "owner substitution")
    require(targets["TypeFirst"][:4] != targets["MethodFirst"][:4]
            and targets["TypeFirst"][4:] == targets["MethodFirst"][4:] == ["I", "S"],
            "owner and method parameters")
    require(targets["Signed"][:4] != targets["OneArgument"][:4]
            and targets["TwoArguments"][4:] == ["-", "IS"], "generic arity")
    require(len({rows[0][6] for rows in groups.values()}) == len(groups), "distinct MVIDs")
    for key, rows in groups.items():
        require([r[:5] for r in rows] == [r[:5] for r in normal], f"{key} caller changed")
        missing = {r[0] for r in rows if r[-1] == "missing"}
        constrained = {r[0] for r in rows if r[-1] == "constraint"}
        require(missing == (MISSING if key == "changed" else set()), f"{key} missing {missing}")
        require(constrained == ({"Constrained"} if key == "changed" else set()),
                f"{key} constraints {constrained}")
        if key == "forwarded":
            require(all(r[5] == "Moved" and r[-1] == "forwarded" for r in rows), "forwarding")
        if key == "reordered":
            for row in rows:
                if row[0] in {"Signed", "Unsigned", "RightItem", "LeftItem"}:
                    require(row[8] != targets[row[0]][3], f"{row[0]} MethodDef was not reordered")


def wasm_command(work: Path, packs: Path) -> list[str | Path]:
    sys.path.insert(0, str(HERE.parent))
    from typed_sdk.wasm import Toolchain

    toolchain = Toolchain(packs.resolve(strict=True))
    src = HERE.parents[2] / "src"
    js = work / "method_identity.js"
    for command in (toolchain.cxx, [toolchain.node]):
        subprocess.run([*command, "--version"], cwd=work, env=toolchain.env, check=True, timeout=60)
    # Read the exact same DLLs as the native process, including the host runtime
    # metadata used by the type-forwarding and public-key controls.
    subprocess.run([*toolchain.cxx, "-std=c++17", "-fexceptions", "-O1", "-Wall", "-Wextra",
                    "-Werror", "-I", src, "-sENVIRONMENT=node", "-sNODERAWFS=1",
                    "-sALLOW_MEMORY_GROWTH", "-sSTACK_OVERFLOW_CHECK=2",
                    *(src / f"{unit}.cpp" for unit in WASM_UNITS),
                    HERE / "method_identity_test.cpp", "-o", js],
                   cwd=work, env=toolchain.env, timeout=600, check=True)
    for path in (js, js.with_suffix(".wasm")):
        print(path.name, "SHA-256", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    return [toolchain.node, js]


def verify(work: Path, native: Path | None, packs: Path | None = None) -> None:
    require(native is not None or packs is not None, "no comparison backend selected")
    if native:
        native = native.resolve(strict=True)
    project = HERE / "Oracle.csproj"
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    require(sdk.startswith("10."), "use .NET 10 SDK")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", project, "-c", "Release", "--artifacts-path", work,
                    "--nologo", "-maxcpucount:1"], env=env, cwd=work, timeout=180, check=True)
    root = work / "bin/Oracle/release"
    subprocess.run(["dotnet", root / "Oracle.dll", work, *VARIANTS], env=env, cwd=work,
                   timeout=60, check=True)
    runtime_file = work / "runtime.path"
    runtime = Path(runtime_file.read_text(encoding="utf-8")).resolve(strict=True)
    runtime_file.unlink()
    for path in sorted(root.rglob("*.dll")):
        print(path.relative_to(root), "SHA-256", hashlib.sha256(path.read_bytes()).hexdigest())
    expected = {key: (work / f"{key}.clr").read_text(encoding="utf-8").splitlines()
                for key in VARIANTS}
    check_coverage(expected)

    def compare(command: list[str | Path], backend: str, suffix: str) -> None:
        print("NovaCLR", backend, flush=True)
        for key, rows in expected.items():
            actual = work / f"{key}.{suffix}"
            with actual.open("wb") as output:
                subprocess.run([*command, key, runtime], cwd=root, env=env, timeout=60,
                               stdout=output, check=True)
            observed = actual.read_text(encoding="utf-8").splitlines()
            if observed != rows:
                diff = difflib.unified_diff(rows, observed, ".NET 10", f"NovaCLR {backend}", lineterm="")
                raise RuntimeError(f"{key} mismatch\n" + "\n".join(diff))
            print(f"{key}: {len(rows)} positions match", flush=True)
        print("140 positions, 10 missing methods, 1 rejected closure, context and catalog checks passed")

    if native:
        compare([native], "native", "nova")
    if packs:
        compare(wasm_command(work, packs), "Wasm32 / Node", "wasm.nova")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, help="native method_identity_test executable")
    parser.add_argument("--packs", type=Path, help=".NET packs directory for a Wasm32 build and Node run")
    parser.add_argument("--out", type=Path, help="retain outputs in a new directory")
    args = parser.parse_args()
    if not args.native and not args.packs:
        parser.error("provide --native, --packs or both")
    if args.out:
        directory = args.out.resolve()
        directory.mkdir(parents=True, exist_ok=False)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-method-identity-"))
    try:
        verify(directory, args.native, args.packs)
    except BaseException:
        print("Retained failed fixture in", directory)
        raise
    if not args.out:
        shutil.rmtree(directory)
