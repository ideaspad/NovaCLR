"""Compare nested/derived readonly static fields, BeforeFieldInit ordering, and failure caching with .NET 10.0.14."""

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


def verify(work, native, plain=None, audit=None, checks=None):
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

    normal = work / "declared"
    moved = work / "moved"
    for case in (normal, moved):
        case.mkdir()
        define = ["/define:MOVED"] if case == moved else []
        for name, refs in (("Root", ()), ("Middle", ("Root",)), ("Leaf", ("Root", "Middle")),
                           ("Client", ("Root", "Middle", "Leaf")), ("Oracle", ("Client",))):
            if case == moved and name in ("Client", "Oracle"):
                shutil.copyfile(normal / (name + ".dll"), moved / (name + ".dll"))
                continue
            target = "/target:exe" if name == "Oracle" else "/target:library"
            run(case, *csc, *define, target, "/out:" + name + ".dll",
                *("/r:" + ref + ".dll" for ref in refs), CASES / (name + ".cs"))
        framework = {"name": "Microsoft.NETCore.App", "version": VERSION}
        options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
        (case / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")
        trace = run(case, "dotnet", "Oracle.dll")
        rows = [line.split() for line in trace.splitlines()]
        if len(rows) != 42:
            raise RuntimeError(f"unexpected trace ({len(rows)} rows)\n{trace}")
        (case / "trace.txt").write_text(trace, encoding="utf-8")
        tsv = run(case, "dotnet", "Oracle.dll", "--tsv")
        tsv_rows = [line.split("\t") for line in tsv.splitlines()]
        if len(tsv_rows) != 25:
            raise RuntimeError(f"unexpected tsv ({len(tsv_rows)} rows)\n{tsv}")
        (case / "cases.tsv").write_text(tsv, encoding="utf-8")
        print(f"Microsoft .NET {VERSION} {case.name} rows={len(rows)} tsv={len(tsv_rows)}", flush=True)
        if native:
            output = run(case, native.resolve(strict=True), "Root.dll", "Middle.dll", "Leaf.dll",
                         "Client.dll", "trace.txt")
            if output.strip() != "NestedReadonly contexts=2 rows=84 stale=1 late=2":
                raise RuntimeError(f"unexpected output\n{output}")
            print("NovaCLR", case.name, output.strip(), flush=True)
        if plain:
            out_plain = run(case, plain.resolve(strict=True), "--load", "Root.dll", "--load", "Middle.dll",
                            "--load", "Leaf.dll", "Client.dll", "cases.tsv")
            if len([l for l in out_plain.splitlines() if l.startswith("PASS ")]) != 25:
                raise RuntimeError(f"unexpected plain output\n{out_plain}")
            print(f"NovaCLR-plain {case.name} pass=25 rows=125", flush=True)
        if audit:
            out_audit = run(case, audit.resolve(strict=True), "--load", "Root.dll", "--load", "Middle.dll",
                            "--load", "Leaf.dll", "Client.dll", "cases.tsv", "raw.tsv", "managed.tsv")
            if len([l for l in out_audit.splitlines() if l.startswith("PASS ")]) != 25:
                raise RuntimeError(f"unexpected audit output\n{out_audit}")
            print(f"NovaCLR-audit {case.name} pass=25 rows=125", flush=True)
    if checks:
        neg = work / "negative"
        stub = neg / "stub"
        stub.mkdir(parents=True)
        (stub / "CycleA.cs").write_text("public class CycleA { public static readonly int X = 1; }\n", encoding="utf-8")
        run(stub, *csc, "/target:library", "/out:CycleA.dll", stub / "CycleA.cs")
        (stub / "CycleB.cs").write_text("public class CycleB { public static readonly int Y = 2; }\n", encoding="utf-8")
        run(stub, *csc, "/target:library", "/out:CycleB.dll", stub / "CycleB.cs")
        (neg / "CycleB.cs").write_text("public class CycleB : CycleA { public static readonly int Y = 2; }\n", encoding="utf-8")
        run(neg, *csc, "/target:library", "/out:CycleB.dll", "/r:" + str(stub / "CycleA.dll"), neg / "CycleB.cs")
        (neg / "CycleA.cs").write_text("public class CycleA : CycleB { public static readonly int X = 1; }\n", encoding="utf-8")
        run(neg, *csc, "/target:library", "/out:CycleA.dll", "/r:" + str(stub / "CycleB.dll"), neg / "CycleA.cs")
        (neg / "CycleClient.cs").write_text(
            "public static class Guest { public static int Read(int x) => CycleA.X + x; }\n", encoding="utf-8")
        run(neg, *csc, "/target:library", "/out:CycleClient.dll", "/r:" + str(stub / "CycleA.dll"), neg / "CycleClient.cs")
        (neg / "BadBase.cs").write_text(
            "public class BadDerived : System.Exception { public static readonly int X = 1; }\n", encoding="utf-8")
        run(neg, *csc, "/target:library", "/out:BadBase.dll", neg / "BadBase.cs")
        (neg / "BadClient.cs").write_text(
            "public static class Guest { public static int Read(int x) => BadDerived.X + x; }\n", encoding="utf-8")
        run(neg, *csc, "/target:library", "/out:BadClient.dll", "/r:BadBase.dll", neg / "BadClient.cs")
        output = run(work, checks.resolve(strict=True),
                     normal / "Root.dll", normal / "Middle.dll", normal / "Leaf.dll", normal / "Client.dll",
                     moved / "Root.dll", moved / "Middle.dll", moved / "Leaf.dll",
                     neg / "CycleA.dll", neg / "CycleB.dll", neg / "CycleClient.dll",
                     neg / "BadBase.dll", neg / "BadClient.dll")
        print("NovaCLR-checks", output.strip(), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--checks", type=Path)
    parser.add_argument("--output", type=Path, help="keep cases and oracle traces in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native, args.plain, args.audit, args.checks)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-nested-readonly-") as folder:
            verify(Path(folder).resolve(), args.native, args.plain, args.audit, args.checks)
