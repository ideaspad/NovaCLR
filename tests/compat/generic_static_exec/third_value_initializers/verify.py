"""Compare closed static initialization across three assemblies with Microsoft .NET 10.0.14."""

import argparse
import collections
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

CASES = Path(__file__).resolve().parent / "cases"
SDK, VERSION = "10.0.403", "10.0.14"


def run(folder, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"platform", "lib"}}
    env.update(DOTNET_CLI_HOME=str(folder), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    result = subprocess.run(args, cwd=folder, env=env, capture_output=True,
                            encoding="utf-8", errors="replace", timeout=180)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout


def verify(folder, host):
    match = re.search(rf"^{re.escape(SDK)} \[(.+)\]$", run(folder, "dotnet", "--list-sdks"), re.MULTILINE)
    if not match:
        raise RuntimeError(f"requires SDK {SDK}")
    base = Path(match[1])
    refs = base.parent / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    csc = ["dotnet", base / SDK / "Roslyn/bincore/csc.dll", "/noconfig", "/nostdlib", "/nologo", "/parallel-",
           "/optimize+", "/warnaserror+", "/langversion:14", "/deterministic"]
    for name in ("System.Runtime", "System.Console", "System.Threading.Thread"):
        csc.append("/r:" + str(refs / (name + ".dll")))
    inputs = ("Parts.dll", "Store.dll", "Guest.dll")
    for image in inputs:
        run(folder, *csc, "/target:library", "/out:" + image, CASES / Path(image).with_suffix(".cs"))
        csc.append("/r:" + image)
    run(folder, *csc, "/target:exe", "/out:Oracle.dll", CASES / "Oracle.cs")
    settings = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": VERSION},
                "rollForward": "Disable"}
    (folder / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": settings}), encoding="utf-8")
    trace = run(folder, "dotnet", "Oracle.dll")
    rows = [line.split() for line in trace.splitlines()]
    if any(len(r) != 6 for r in rows) or collections.Counter(r[0] for r in rows) != {"0": 27, "1": 8, "2": 22}:
        raise RuntimeError(f"unrecognized oracle phases\n{trace}")
    faults = [(r[1], r[2]) for r in rows if r[4] != "0"]
    if faults != [("2", "Fail"), ("2", "Fail"), ("1", "Fail"), ("2", "Fail"), ("2", "Read")]:
        raise RuntimeError(f"unexpected oracle faults\n{trace}")
    (folder / "trace.txt").write_text(trace, encoding="utf-8")
    print(f"Microsoft .NET {VERSION} SDK {SDK} rows={len(rows)} faults={len(faults)}", flush=True)
    for image in inputs:
        print(image, "SHA256", hashlib.sha256((folder / image).read_bytes()).hexdigest(), flush=True)
    if host:
        actual = run(folder, host.resolve(strict=True), *inputs, "trace.txt")
        expected = "ThirdInitializers contexts=3 public_rows=147 internal_rows=57 invalid=8 gc=10"
        if actual.strip() != expected:
            raise RuntimeError(f"unexpected native output\n{actual}")
        print("NovaCLR", expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain DLLs and trace in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-third-initializers-") as directory:
            verify(Path(directory).resolve(), args.native)
