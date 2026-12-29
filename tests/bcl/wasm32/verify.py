"""python -B tests/bcl/wasm32/verify.py PATH_TO_NATIVEAOT_CORELIB

Offline TASK-008 metadata cross-check. Requires .NET 10 SDK, the 10.0.14
reference pack and x64 Windows runtime. Exits nonzero on any disagreement.
No assembly under inspection is used as an execution dependency.
"""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", type=Path)
    candidate = parser.parse_args().candidate.resolve(strict=True)
    source = Path(__file__).resolve().parent
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    reference = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll"
    native = dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll"
    with tempfile.TemporaryDirectory(prefix="nova-bcl-oracle-") as temp:
        work = Path(temp)
        sdk = subprocess.check_output([dotnet, "--version"], cwd=work, timeout=30, text=True).strip()
        if not sdk.startswith("10."):
            raise RuntimeError("Requires SDK 10")
        print("SDK", sdk, flush=True)
        for name in ("Oracle.csproj", "Program.cs"):
            shutil.copyfile(source / name, work / name)
        subprocess.run([dotnet, "build", "-c", "Release", "--disable-build-servers",
                        "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "-v:q"],
                       cwd=work, check=True, timeout=180)
        subprocess.run([dotnet, "bin/Release/net10.0/Oracle.dll", candidate, reference, native],
                       cwd=work, check=True, timeout=60)


if __name__ == "__main__":
    main()
