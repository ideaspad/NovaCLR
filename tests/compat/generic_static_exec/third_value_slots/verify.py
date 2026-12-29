"""Build three application images and compare NovaCLR with Microsoft .NET 10.0.14."""

import argparse
from collections import Counter
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


CASES = Path(__file__).resolve().parent / "cases"
SDK, VERSION = "10.0.403", "10.0.14"
IMAGES = ["Parts.dll", "Store.dll", "Guest.dll"]


def run(folder, *args):
    env = {key: value for key, value in os.environ.items() if key.lower() not in ("lib", "platform")}
    env.update(DOTNET_CLI_HOME=str(folder), DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    result = subprocess.run(args, cwd=folder, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=180, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{args[0]} exit code {result.returncode}\n{result.stdout}")
    return result.stdout


def verify(folder, host):
    installed = run(folder, "dotnet", "--list-sdks")
    sdk = re.search(rf"^{re.escape(SDK)} \[(.+)\]$", installed, re.MULTILINE)
    if not sdk:
        raise RuntimeError(f"requires SDK {SDK}")
    base = Path(sdk[1])
    reference = base.parent / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    csc = ["dotnet", base / SDK / "Roslyn/bincore/csc.dll", "/noconfig", "/nostdlib", "/nologo",
           "/parallel-", "/langversion:14", "/optimize+", "/deterministic", "/warnaserror+"]
    for name in ("System.Runtime", "System.Console", "System.Threading.Thread"):
        csc.append("/r:" + str(reference / (name + ".dll")))
    compiler = list(csc)
    for name in IMAGES:
        run(folder, *csc, "/target:library", "/out:" + name, CASES / Path(name).with_suffix(".cs"))
        csc.append("/r:" + name)
    run(folder, *csc, "/target:exe", "/out:Oracle.dll", CASES / "Oracle.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": VERSION}
    options = {"framework": framework, "tfm": "net10.0", "rollForward": "Disable"}
    (folder / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")
    trace = run(folder, "dotnet", "Oracle.dll")
    rows = [line.split() for line in trace.splitlines()]
    if Counter(r[0] for r in rows) != {"0": 39, "1": 10, "2": 18} or any(len(r) != 6 for r in rows):
        raise RuntimeError(f"unexpected phases\n{trace}")
    faults = [(r[1], r[2]) for r in rows if r[4] != "0"]
    if faults != [("2", "Fault"), ("2", "Read"), ("0", "Read"), ("2", "ReadLocal")]:
        raise RuntimeError(f"unexpected faults\n{trace}")
    (folder / "trace.txt").write_text(trace, encoding="utf-8")
    print(f"Microsoft .NET {VERSION} SDK {SDK} rows={len(rows)} faults={len(faults)}", flush=True)
    for image in IMAGES:
        print(image, "SHA256", sha256((folder / image).read_bytes()).hexdigest(), flush=True)
    if host:
        # Same namespace, name, tokens and layout. Only the assembly differs.
        other = folder / "different"
        other.mkdir()
        run(other, *compiler, "/target:library", "/out:Other.dll", CASES / "Parts.cs")
        run(other, *compiler, "/target:library", "/out:Store.dll", "/r:Other.dll", CASES / "Store.cs")
        actual = run(folder, host.resolve(strict=True), *IMAGES, "trace.txt", other / "Other.dll", other / "Store.dll")
        expected = "ThirdValues contexts=3 public_rows=171 internal_rows=67 invalid=11 gc=11"
        if actual.strip() != expected:
            raise RuntimeError(f"unexpected native replay\n{actual}")
        print("NovaCLR", expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="save the images and trace to a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-third-values-") as directory:
            verify(Path(directory).resolve(), args.native)
