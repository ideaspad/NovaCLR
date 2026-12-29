"""Compare a chain of readonly string fields and weak observers with .NET 10.0.14."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


CASES = Path(__file__).resolve().parent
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
    for name in ("System.Runtime", "System.Console"):
        csc.append("/r:" + str(reference / (name + ".dll")))
    for name, references in (("Leaf", ()), ("Store", ("Leaf",)), ("Peer", ("Store", "Leaf")),
                             ("Client", ("Leaf", "Store", "Peer")), ("Oracle", ("Client", "Store"))):
        refs = ["/r:" + dep + ".dll" for dep in references]
        target = "/target:exe" if name == "Oracle" else "/target:library"
        run(work, *csc, target, "/out:" + name + ".dll", *refs, CASES / (name + ".cs"))
    framework = {"name": "Microsoft.NETCore.App", "version": VERSION}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    (work / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")
    trace = run(work, "dotnet", "Oracle.dll")
    rows = [line.split() for line in trace.splitlines()]
    collected = [r[3] for r in rows if r[1] == "Collect"]
    if len(rows) != 40 or collected != ["1", "1", "1", "0", "1", "1", "0", "1", "0", "1", "0", "1"]:
        raise RuntimeError(f"unexpected trace\n{trace}")
    (work / "trace.txt").write_text(trace, encoding="utf-8")
    collections = len(collected) + sum(r[1] == "CollectStore" for r in rows)
    print(f"Microsoft .NET {VERSION} rows={len(rows)} collections={collections}", flush=True)
    if native:
        output = run(work, native.resolve(strict=True), "Leaf.dll", "Store.dll", "Peer.dll", "Client.dll", "trace.txt")
        if output.strip() != "ReadonlyStrings contexts=2 rows=80 collections=26 late=2":
            raise RuntimeError(f"unexpected output\n{output}")
        print("NovaCLR", output.strip(), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="keep cases and oracle traces in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-readonly-strings-") as folder:
            verify(Path(folder).resolve(), args.native)
