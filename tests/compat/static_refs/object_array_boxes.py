"""Compare boxed structs held by static object arrays against .NET 10.0.14.

Use --source StaticObjectArrayBoxes.cs --native compat_static_refs.exe --out NEW.
The existing C11 consumer alternates two separately loaded images and repeats
both input orders in fresh contexts. A failing check returns nonzero.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


SDK = "10.0.403"
RUNTIME = "10.0.14"
GROUPS = {
    "array": ("Seed", "Alive", "Inspect", "Publish", "Inspect", "InspectMirror", "Swap", "Inspect",
              "Alive", "InspectMirror", "DropDirect", "Refill", "WrongType", "Alive", "Last",
              "Alive", "WrongType", "Reset", "Empty"),
    "direct": ("DirectSeed", "Alive", "InspectMirror", "DropDirect", "Alive", "Refill", "WrongType",
               "Alive", "Last", "Alive", "WrongType", "Reset", "Empty"),
    "handoff": ("DirectSeed", "Alive", "Republish", "InspectMirror", "Alive", "DropDirect",
                "Alive", "Detach", "Alive", "Reset", "Empty"),
}
ORACLE = """
using System;

internal static class Oracle
{
    private static void Emit(string method, Func<int, int> call, int seed)
    {
        Console.WriteLine($"{method} 1 0 {seed} {call(seed)}");
    }

    public static void Main(string[] args)
    {
        int seed = int.Parse(args[0]);
        int index = 0;
        switch (args[1])
        {
METHODS
            default: throw new InvalidOperationException();
        }
    }
}
"""


def run(work, *arguments):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}
    env.update(DOTNET_CLI_HOME=str(work), DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    result = subprocess.run(arguments, cwd=work, env=env, timeout=180, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f"{arguments[0]} exited {result.returncode}\n{result.stdout}")
    return result.stdout


def prepare(work, source):
    entries = run(work, "dotnet", "--list-sdks").splitlines()
    root = next((Path(m[1]) for line in entries
                 if (m := re.fullmatch(re.escape(SDK) + r" \[(.+)\]", line))), None)
    if root is None:
        raise RuntimeError(f"requires SDK {SDK}")
    csc = root / SDK / "Roslyn/bincore/csc.dll"
    reference = root.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    compile_args = ["dotnet", csc, "/noconfig", "/nostdlib", "/nologo", "/parallel-", "/optimize+",
                    "/langversion:14", "/deterministic", "/warnaserror+"]
    for name in ("System.Runtime", "System.Console"):
        compile_args.append("/r:" + str(reference / (name + ".dll")))
    run(work, *compile_args, "/target:library", "/out:StaticRefs.dll", source)
    chunks = []
    for group, names in GROUPS.items():
        chunks.append(f'            case "{group}":')
        for name in names:
            chunks.append(f'                Emit("{name}", StaticRefs.{name}, unchecked(seed + 17 * index++));')
        chunks.append("                break;")
    (work / "Oracle.cs").write_text(ORACLE.replace("METHODS", "\n".join(chunks)), encoding="utf-8")
    run(work, *compile_args, "/target:exe", "/out:Oracle.dll", "/r:StaticRefs.dll", "Oracle.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    (work / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")
    for group, names in GROUPS.items():
        for index, seed in enumerate((-7123, 2147483601)):
            trace = run(work, "dotnet", "Oracle.dll", str(seed), group)
            rows = [line.split() for line in trace.splitlines()]
            if tuple(row[0] for row in rows) != names or any(row[1:3] != ["1", "0"] for row in rows):
                raise RuntimeError("malformed reference output")
            if [r[4] for r in rows if r[0] == "Alive"] != ["1", "1", "1", "0"] or rows[-1][4] != "7":
                raise RuntimeError("incorrect reference lifetime")
            (work / f"{group}-{index}.txt").write_text(trace, encoding="ascii")
    print(hashlib.sha256((work / "StaticRefs.dll").read_bytes()).hexdigest(), "StaticRefs.dll")


def verify(work, native):
    for group, names in GROUPS.items():
        output = run(work, native, "StaticRefs.dll", f"{group}-0.txt", f"{group}-1.txt")
        (work / f"{group}.log").write_text(output, encoding="utf-8")
        expected = 4 * len(names)
        if output.strip() != f"replays=4 calls={expected} rows={expected}":
            raise RuntimeError("incomplete native replay")
        print("PASS", group, output.strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "native", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    prepare(args.out.resolve(), args.source.resolve())
    verify(args.out.resolve(), args.native.resolve())
