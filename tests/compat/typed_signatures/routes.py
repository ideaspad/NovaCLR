"""Run the nested-generic C ABI checks against the same Shapes.dll as the metadata tests."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path)
    parser.add_argument("dll", type=Path)
    args = parser.parse_args()
    dll = args.dll.resolve(strict=True)
    print("Shapes.dll SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    # The shared CTest fixture publishes only the DLL and its reflection
    # transcript. Select an installed .NET 10 patch without touching either.
    with tempfile.TemporaryDirectory(prefix="novaclr-routes-") as tmp:
        work = Path(tmp)
        config = work / "Shapes.runtimeconfig.json"
        config.write_text(json.dumps({"runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "LatestPatch",
            "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.0"},
        }}), encoding="utf-8")
        rows = subprocess.check_output(
            ["dotnet", "exec", "--runtimeconfig", config, dll, "--routes"], cwd=work, timeout=30)
        reference = work / "routes.txt"
        reference.write_bytes(rows)
        print(rows.decode("ascii").replace("\r\n", "\n"), end="", flush=True)
        subprocess.run([args.native.resolve(strict=True), dll, reference], cwd=work, check=True, timeout=45)


if __name__ == "__main__":
    main()
