"""Compare cross-module generic constraint binding against .NET 10 reflection."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def build(project: str, work: Path, env: dict[str, str], *properties: str) -> Path:
    work.mkdir(exist_ok=True)
    subprocess.run(["dotnet", "build", HERE / project / f"{project}.csproj",
                    "-c", "Release", "--nologo", "-maxcpucount:1", "-p:NuGetAudit=false",
                    "--artifacts-path", work, *properties], cwd=work, env=env,
                   check=True, timeout=180)
    return work / "bin" / project / "release" / f"{project}.dll"


def forwarded(work: Path, native: Path, env: dict[str, str], other: Path) -> None:
    client = build("ScopeClient", work, env)
    target = client.with_name("Target.dll")
    bridge = build("Bridge", work / "forwarded", env, "-p:Forwarding=true")

    def capture(name: str, *args: str | Path) -> list[str]:
        output = work / name
        with output.open("wb") as out:
            subprocess.run(args, cwd=work, env=env, check=True, timeout=90, stdout=out)
        return output.read_text(encoding="utf-8").splitlines()

    oracle = capture("forwarded.txt", "dotnet", client, bridge, target)
    if len(oracle) != 18:
        raise RuntimeError(f"unexpected forwarded row count {len(oracle)}")
    for mode, refused in (("shared", 0), ("split", 5), ("restored", 0)):
        rows = [line for line in oracle if line.startswith(mode + " ")]
        if (len(rows) != 6 or len({line.split()[1] for line in rows}) != 6 or
                sum(line.endswith(" rejected") for line in rows) != refused):
            raise RuntimeError(f"unexpected {mode} outcomes {rows}")
    actual = capture("forwarded-native.txt", native, "--scopes", client, bridge, target, other)
    if actual != oracle:
        raise RuntimeError(f"forwarded constraints differ\nCLR {oracle}\nNovaCLR {actual}")
    for path in (client, bridge, target, work / "forwarded.txt"):
        print(path.relative_to(work).as_posix(), "SHA-256", hashlib.sha256(path.read_bytes()).hexdigest())
    print("forwarded constraints shared=6/6 split=1/6 restored=6/6 missing_or_stale_or_ambiguous=24")


def check_inputs(native: Path, caller: Path, target: Path, expected: Path) -> None:
    # Both original positions succeed with a caller-scoped argument. The
    # aggregate counts still match if one is silently replaced by the other.
    rows = expected.read_text(encoding="utf-8").splitlines()
    one = next(line for line in rows if line.startswith("Concrete.Inherited "))
    two = next(line for line in rows if line.startswith("Concrete.Nested "))
    for name, replacement, diagnostic in (
        ("duplicate", one, "duplicate constraint input"),
        ("foreign-site", two.replace("Concrete.Nested", "Concrete.Unknown"), "wrong caller site or IL token"),
        ("foreign-token", one.replace("Concrete.Inherited", "Concrete.Nested"), "wrong caller site or IL token"),
    ):
        changed = rows.copy()
        changed[rows.index(two)] = replacement
        path = expected.with_name(name + ".txt")
        path.write_text("\n".join(changed) + "\n", encoding="utf-8")
        result = subprocess.run([native, caller, target, path], cwd=expected.parent,
                                capture_output=True, timeout=30, encoding="utf-8")
        if result.returncode != 1 or result.stderr.strip() != diagnostic:
            raise RuntimeError(f"expected rejection of {name}, got {result.returncode} {result.stderr}")
    print("input checks duplicate=1 foreign_site=1 foreign_token=1")


def verify(work: Path, native: Path) -> None:
    env = {**os.environ, "LIB": "", "Platform": "AnyCPU", "DOTNET_CLI_UI_LANGUAGE": "en",
           "DOTNET_PROCESSOR_COUNT": "2"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, text=True, timeout=30)
    if not sdk.startswith("10."):
        raise RuntimeError(f"Expected .NET 10 SDK, got {sdk.strip()}")
    print("SDK", sdk.strip(), flush=True)
    caller = build("Caller", work, env)
    target = caller.with_name("Target.dll")
    expected = work / "oracle.txt"
    subprocess.run(["dotnet", caller, expected], cwd=work, env=env, check=True, timeout=60)
    # The caller is compiled once. Load it in a fresh process beside a target
    # with the same identity and method signatures but different constraints.
    alternate = work / "alternate"
    other = build("Target", alternate, env, "-p:DefineConstants=ALTERNATE")
    for path in (caller, caller.with_suffix(".deps.json"), caller.with_suffix(".runtimeconfig.json")):
        shutil.copyfile(path, other.with_name(path.name))
    changed = alternate / "oracle.txt"
    subprocess.run(["dotnet", other.with_name(caller.name), changed, "alternate"],
                   cwd=work, env=env, check=True, timeout=60)
    for path in (caller, target, expected, other, changed):
        print(path.relative_to(work).as_posix(), "SHA-256", hashlib.sha256(path.read_bytes()).hexdigest(),
              flush=True)
    core = Path((work / "oracle.txt.corelib").read_text(encoding="utf-8")).resolve(strict=True)
    facade = core.with_name("System.Runtime.dll")
    subprocess.run([native, caller, target, expected, other, changed, facade, core],
                   cwd=work, check=True, timeout=90)
    nested = work / "nested.txt"
    subprocess.run(["dotnet", caller, nested, "nested"], cwd=work, env=env, check=True, timeout=60)
    subprocess.run([native, "--nested", caller, target, nested, facade, core],
                   cwd=work, check=True, timeout=90)
    check_inputs(native, caller, target, expected)
    forwarded(work, native, env, other)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path, help="Keep inputs and oracle in a fresh directory")
    args = parser.parse_args()
    if args.out is not None:
        directory = args.out.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-linked-constraints-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Retained failed fixture in", directory)
        raise
    if args.out is None:
        shutil.rmtree(directory)
