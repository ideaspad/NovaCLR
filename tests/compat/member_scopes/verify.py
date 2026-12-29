"""Compare real reflection identities with the native loaded closure."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def verify(native: Path, work: Path) -> None:
    env = {**os.environ, "DOTNET_CLI_UI_LANGUAGE": "en", "DOTNET_PROCESSOR_COUNT": "1"}
    env.pop("PLATFORM" if os.name == "nt" else "Platform", None)
    env.pop("LIB", None)

    def run(cwd, *args):
        result = subprocess.run(args, cwd=cwd, env=env, timeout=240, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        if result.returncode:
            raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
        return result.stdout.strip()

    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError(f"expected .NET SDK 10, found {sdk}")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "--artifacts-path", work,
        "--configuration", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    cwd = work / "bin/Oracle/release"
    print("SDK", sdk)
    for assembly in ("Data.dll", "Provider.dll", "Consumer.dll"):
        print(assembly, hashlib.sha256((cwd / assembly).read_bytes()).hexdigest())
    oracle = run(cwd, "dotnet", "Oracle.dll").splitlines()
    print("\n".join(oracle), flush=True)
    for mode, missing in (("split", 6), ("shared", 0)):
        rows = [line for line in oracle if line.startswith(mode + " ")]
        if len(rows) != 9 or len({row.split()[1] for row in rows}) != 9 or sum(
            line.endswith(" missing") for line in rows
        ) != missing:
            raise RuntimeError(f"unexpected {mode} reflection identities")
    actual = run(cwd, native).splitlines()
    pending = "PASS pending grants: supply, independent owner, reload, destruction, retry and retention"
    if not actual or actual[0] != pending:
        raise RuntimeError("missing pending grant checks")
    print(actual.pop(0))
    if len(oracle) != 18 or actual != oracle:
        raise RuntimeError("unexpected native rows\n" + "\n".join(actual))
    print("PASS 18 identities before and after unloading and reloading the provider")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-member-scopes-") as directory:
        verify(options.native.resolve(), Path(directory))
