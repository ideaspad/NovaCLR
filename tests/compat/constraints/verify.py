"""Compare closed instantiation eligibility against .NET 10 reflection."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work: Path, native: Path) -> None:
    project = Path(__file__).with_name("Constraints.csproj").resolve()
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, timeout=30, text=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk.strip(), flush=True)
    subprocess.run(["dotnet", "build", project, "-c", "Release", "--artifacts-path", work,
                    "--nologo", "-maxcpucount:1"], cwd=work, env=env, timeout=120, check=True)
    dll = work / "bin/Constraints/release/Constraints.dll"
    oracle = work / "oracle.txt"
    print("SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    subprocess.run(["dotnet", dll, oracle], env=env, cwd=work, timeout=60, check=True)
    subprocess.run([native, dll, oracle], cwd=work, timeout=60, check=True)
    caller = project.parent / "linked/Caller/Caller.csproj"
    subprocess.run(["dotnet", "build", caller, "-c", "Release", "--artifacts-path", work,
                    "--nologo", "-maxcpucount:1"], cwd=work, env=env, timeout=120, check=True)
    client = work / "bin/Caller/release/Caller.dll"
    server = client.with_name("Remote.dll")
    for file in (client, server, client.with_name("Contracts.dll")):
        print(file.name, "SHA-256", hashlib.sha256(file.read_bytes()).hexdigest(), flush=True)
    linked = work / "linked.txt"
    subprocess.run(["dotnet", client, linked], cwd=work, env=env, timeout=60, check=True)
    # Keep the caller unchanged. A single replacement graph contains both
    # the local base projections and the longer chain across three modules.
    rebased = work / "rebased"
    remote = project.parent / "linked/Remote/Remote.csproj"
    subprocess.run(["dotnet", "build", remote, "-c", "Release", "--artifacts-path", rebased,
                    "-p:Hierarchy=true", "-p:DefineConstants=REBASED", "--nologo", "-maxcpucount:1"],
                   cwd=work, env=env, timeout=120, check=True)
    alternate = rebased / "bin/Remote/release"
    for suffix in (".dll", ".deps.json", ".runtimeconfig.json"):
        shutil.copyfile(client.with_suffix(suffix), alternate / client.with_suffix(suffix).name)
    subprocess.run(["dotnet", alternate / client.name, linked, "mixed"],
                   cwd=work, env=env, timeout=60, check=True)
    subprocess.run(["dotnet", alternate / client.name, linked, "hierarchy"],
                   cwd=work, env=env, timeout=60, check=True)
    # Keep every image except the intermediate dependency unchanged.
    strict = work / "strict"
    middle = project.parent / "linked/Contracts/Contracts.csproj"
    subprocess.run(["dotnet", "build", middle, "-c", "Release", "--artifacts-path", strict,
                    "-p:Hierarchy=true", "-p:DefineConstants=STRICT_MIDDLE", "--nologo", "-maxcpucount:1"],
                   cwd=work, env=env, timeout=120, check=True)
    replaced = strict / "run"
    shutil.copytree(alternate, replaced)
    shutil.copyfile(strict / "bin/Contracts/release/Contracts.dll", replaced / "Contracts.dll")
    subprocess.run(["dotnet", replaced / client.name, str(linked) + ".strict", "hierarchy"],
                   cwd=work, env=env, timeout=60, check=True)
    for suffix in (".closed", ".third", ".lists", ".declarations", ".core", ".facade", ".collections", ".corelib",
                   ".rebased", ".mixed", ".middle", ".root", ".paths", ".strict.middle",
                   ".strict.paths", ".arrays", ".lift"):
        file = linked.with_name(linked.name + suffix)
        print(file.name, "SHA-256", hashlib.sha256(file.read_bytes()).hexdigest(), flush=True)
    subprocess.run([native, client, server, linked], cwd=work, timeout=60, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path, help="Keep inputs and the independent reference in a fresh directory")
    args = parser.parse_args()
    if args.out is not None:
        directory = args.out.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-constraints-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Retained failed fixture in", directory)
        raise
    if args.out is None:
        shutil.rmtree(directory)
