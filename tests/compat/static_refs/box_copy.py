"""Compare persistent boxed struct copies against .NET 10.0.14.

Use --source StaticBoxCopy.cs --native box_copy.exe --runtime FRAMEWORK --out NEW.
The C11 box_copy_consumer.c host alternates two separately loaded images and repeats
both input orders in fresh contexts. A failing check returns nonzero.
Build with an MSVC x64 release library from the directory containing this script.
cl /nologo /std:c11 /W4 /WX /MD /I ../../../docs/contracts box_copy_consumer.c novaclr.lib /Febox_copy.exe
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

# Locked Windows x64 reference images from docs/evidence/bcl-054/loads.csv.
IMAGES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}

GROUPS = {
    "detach": ("Seed", "Detached", "Alive", "ReadDetached", "Clear", "Alive"),
    "transfer": ("Seed", "Alive", "Clone", "Alias", "Partial", "Prefix", "Alive", "Clear", "Alive"),
    "layout": ("Seed", "Read", "Read", "Reliable", "Read", "Alive", "Clear", "Alive"),
    "budget": ("Seed", "Clone", "Reserve", "Read", "Alias", "DropAliases", "Replace", "Read",
               "Release", "Alive", "Clear"),
    "reuse": ("Seed", "Clone", "Reserve", "MoveExisting", "CheckExisting", "Release", "Alive",
              "DropAliases", "Shift", "CheckExisting", "Alive", "Clear"),
}
# Deployment limits are NovaCLR-only assertions. The .NET oracle evaluates
# the exact state before and after the rejected store, without performing it.
FAULTS = {
    "layout": {1: ("Bad", 5, "layout"), 2: ("MoveTemporary", 5, "layout")},
    "budget": {3: ("Replace", 7, "budget")},
}
ALIVE = {
    "detach": ["1", "0"], "transfer": ["1", "1", "0"], "layout": ["1", "0"],
    "budget": ["0"], "reuse": ["1", "0"],
}
ORACLE = """
using System;

internal static class Oracle
{
    private static void Emit(string method, Func<int, int> call, int seed)
    {
        try { Console.WriteLine($"{method} {seed} 0 {call(seed)} -"); }
        catch (InvalidCastException) { Console.WriteLine($"{method} {seed} 6 0 InvalidCastException"); }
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
            if tuple(row[0] for row in rows) != names or any(len(row) != 5 for row in rows):
                raise RuntimeError("malformed reference rows")
            if [r[3] for r in rows if r[0] == "Alive"] != ALIVE[group]:
                raise RuntimeError("reference lifetime mismatch")
            for method, arg, status, result, reason in rows:
                if method == "Partial":
                    if [status, result, reason] != ["6", "0", "InvalidCastException"]:
                        raise RuntimeError("missing partial unboxing fault")
                elif status != "0" or reason != "-":
                    raise RuntimeError("unexpected reference exception")
            (work / f"{group}-{index}.oracle").write_text(trace, encoding="ascii")
            cases = []
            for step, row in enumerate(rows):
                if step in FAULTS.get(group, {}):
                    method, status, reason = FAULTS[group][step]
                    cases.append(f"{method} {row[1]} {status} 0 {reason}")
                cases.append(" ".join(row))
            (work / f"{group}-{index}.txt").write_text("\n".join(cases) + "\n", encoding="ascii")
    print(hashlib.sha256((work / "StaticRefs.dll").read_bytes()).hexdigest(), "StaticRefs.dll")


def verify(work, native, runtime):
    images = [runtime / name for name in IMAGES]
    for image in images:
        if hashlib.sha256(image.read_bytes()).hexdigest() != IMAGES[image.name]:
            raise RuntimeError(f"wrong .NET {RUNTIME} image {image}")
    traces = []
    for index in range(2):
        trace = work / f"all-{index}.txt"
        trace.write_text("".join((work / f"{group}-{index}.txt").read_text(encoding="ascii")
                                 for group in GROUPS), encoding="ascii")
        traces.append(trace)
    count = 2 * sum(len(names) + len(FAULTS.get(group, {})) for group, names in GROUPS.items())
    origin = ("origin=0x06000282 IL_0071 "
              "[System.Private.CoreLib.dll!System.Array.CopyImplUnBoxEachElement]")
    for label, deps, inputs in (("forward", images, traces), ("reverse", images[::-1], traces[::-1])):
        output = run(work, native, *deps, "StaticRefs.dll", *inputs)
        (work / f"{label}.log").write_text(output, encoding="utf-8")
        if output.splitlines()[-1] != f"images=2 calls={count}":
            raise RuntimeError("incomplete native replay")
        for name in ("Bad", "MoveTemporary", "Replace", "Partial"):
            if output.count("fault " + name + " ") != 2:
                raise RuntimeError(f"unexpected fault count {name}")
        if output.count(origin) != 2:
            raise RuntimeError("wrong CoreLib unboxing exception origin")
        print("PASS", label, output.splitlines()[-1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "native", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    prepare(args.out.resolve(), args.source.resolve())
    verify(args.out.resolve(), args.native.resolve(), args.runtime.resolve())
