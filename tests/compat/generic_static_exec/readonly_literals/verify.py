"""Exercise real static-field MemberRefs against storage and literal builds."""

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
    normal, changed = work / "normal", work / "literal"
    normal.mkdir()
    changed.mkdir()
    run(normal, *csc, "/target:library", "/out:Store.dll", CASES / "Fields.cs")
    run(normal, *csc, "/target:library", "/out:Peer.dll", "/define:OTHER", CASES / "Fields.cs")
    run(normal, *csc, "/target:library", "/out:Client.dll", "/r:Store.dll", "/r:other=Peer.dll",
        CASES / "Client.cs")
    run(normal, *csc, "/target:exe", "/out:Oracle.dll", "/r:Client.dll", CASES / "Oracle.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": VERSION}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    (normal / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")
    for name in ("Peer.dll", "Client.dll", "Oracle.dll", "Oracle.runtimeconfig.json"):
        shutil.copyfile(normal / name, changed / name)
    run(changed, *csc, "/target:library", "/out:Store.dll", "/define:LITERAL", CASES / "Fields.cs")
    for folder in (normal, changed):
        trace = run(folder, "dotnet", "Oracle.dll")
        rows = [line.split() for line in trace.splitlines()]
        faults = [r[0] for r in rows if r[3] == "6"]
        attempts = [r[2] for r in rows if r[0] == "Attempts"]
        expected = ["Number", "Wide", "Label", "Marker", "Address", "Null", "Put", "Number"]
        if (len(rows) != 29 or faults != (expected if folder == changed else []) or
                attempts != ["0", "0" if folder == changed else "1", "1"]):
            raise RuntimeError(f"unexpected trace\n{trace}")
        (folder / "trace.txt").write_text(trace, encoding="utf-8")
        print(f"Microsoft .NET {VERSION} {folder.name} rows={len(rows)} faults={len(faults)}", flush=True)
        if native:
            output = run(folder, native.resolve(strict=True), "Store.dll", "Peer.dll", "Client.dll", "trace.txt")
            if output.strip() != "ReadonlyLiterals contexts=2 rows=58 stale=1 late=2":
                raise RuntimeError(f"unexpected output\n{output}")
            print("NovaCLR", folder.name, output.strip(), flush=True)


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
        with tempfile.TemporaryDirectory(prefix="novaclr-readonly-literals-") as folder:
            verify(Path(folder).resolve(), args.native)
