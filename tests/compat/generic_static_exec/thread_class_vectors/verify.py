"""Compare a closed generic thread-static trace with .NET 10.0.14, without a package restore."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


CASES = Path(__file__).resolve().parent / "cases"
SDK = "10.0.403"
VERSION = "10.0.14"


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}
    env.update(DOTNET_CLI_HOME=str(work), DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    result = subprocess.run(args, cwd=work, env=env, timeout=180, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exited {result.returncode}\n{result.stdout}")
    return result.stdout


def verify(work, native):
    entries = run(work, "dotnet", "--list-sdks").splitlines()
    sdk = next((Path(match[1]) for line in entries
                if (match := re.fullmatch(re.escape(SDK) + r" \[(.+)\]", line))), None)
    if sdk is None:
        raise RuntimeError(f"requires SDK {SDK}")
    compiler = sdk / SDK / "Roslyn/bincore/csc.dll"
    reference = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    csc = ["dotnet", compiler, "/noconfig", "/nostdlib", "/nologo", "/parallel-", "/optimize+",
           "/langversion:14", "/deterministic", "/warnaserror+"]
    for name in ("System.Runtime", "System.Console", "System.Threading.Thread"):
        csc.append("/r:" + str(reference / (name + ".dll")))
    run(work, *csc, "/target:library", "/out:ThreadClasses.dll", CASES / "Probe.cs")
    run(work, *csc, "/target:exe", "/out:Oracle.dll", "/r:ThreadClasses.dll", CASES / "Oracle.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": VERSION}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    (work / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")
    trace = run(work, "dotnet", "Oracle.dll")
    if len(trace.splitlines()) != 65 or sum(line.endswith(" 6") for line in trace.splitlines()) != 3:
        raise RuntimeError(f"unexpected oracle trace\n{trace}")
    (work / "trace.txt").write_text(trace, encoding="utf-8")
    digest = hashlib.sha256((work / "ThreadClasses.dll").read_bytes()).hexdigest()
    print(f"Microsoft .NET {VERSION} SDK {SDK} rows=65 failures=3 ThreadClasses.dll SHA256={digest}", flush=True)
    if native is not None:
        result = run(work, native.resolve(strict=True), "ThreadClasses.dll", "trace.txt")
        expected = "ThreadClasses contexts=2 public_rows=16 rejected=6 mutations=4 states=2 rows=130 failures=6"
        if result.strip() != expected:
            raise RuntimeError(f"unexpected native output\n{result}")
        print("NovaCLR", expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="keep cases and oracle trace in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-thread-classes-") as folder:
            verify(Path(folder).resolve(), args.native)
