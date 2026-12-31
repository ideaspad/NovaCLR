"""Run C# 14 delegate combinations through the installed C11 interface."""
from pathlib import Path
import argparse
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "coverage/csharp"))
from observe import observe
from reference import digest, FX, SDK, require, write


def run(folder, label, args):
    with (folder / f"{label}.stdout").open("xb") as out, (folder / f"{label}.stderr").open("xb") as err:
        completed = subprocess.run(args, cwd=folder, stdout=out, stderr=err, timeout=120)
    write(folder / f"{label}.json", dict(command=list(map(str, args)), exit_code=completed.returncode))
    completed.check_returncode()


def reference(folder, optimized):
    folder.mkdir()
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    runtime, console = pack / "System.Runtime.dll", pack / "System.Console.dll"
    sources = ("Signals.cs", "Calls.cs", "Direct.cs")
    inputs = {str(p): digest(p) for p in (dotnet, csc, runtime, console, *(HERE / p for p in sources))}
    for name in sources:
        shutil.copyfile(HERE / name, folder / name)
    flags = [dotnet, csc, "/nologo", "/nostdlib", "/noconfig", "/warnaserror+", "/langversion:14",
             "/deterministic+", f"/r:{runtime}", "/optimize+" if optimized else "/optimize-"]
    run(folder, "library", [*flags, "/target:library", "/out:Switches.dll", "Signals.cs", "Calls.cs"])
    run(folder, "exe", [*flags, "/target:exe", "/out:Direct.dll", "/r:Switches.dll", f"/r:{console}", "Direct.cs"])
    net = dict(name="Microsoft.NETCore.App", version=FX)
    write(folder / "Direct.runtimeconfig.json", dict(runtimeOptions=dict(tfm="net10.0", framework=net,
                                                                        rollForward="Disable")))
    run(folder, "microsoft", [dotnet, "Direct.dll"])
    require(all(digest(Path(path)) == sha for path, sha in inputs.items()), "Build input changed")
    image = "Switches.dll"
    sha = digest(folder / image)
    rows = []
    for row in (folder / "microsoft.stdout").read_text(encoding="ascii").splitlines():
        owner, method, argument, result = row.split()
        rows.append(dict(entry=f"{owner}::{method}", argument=int(argument), expected=int(result),
                         image=image, asm_hash=sha))
    require(len(rows) == len({(r["entry"], r["argument"]) for r in rows}) == 35, "Missing reference row")
    write(folder / "inputs.json", dict(inputs=inputs, image=sha, executor="Microsoft .NET", version=FX, rows=rows))
    return {image: rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--mode", choices=["Release", "Debug"], required=True)
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True)
    results = {}
    for opt in ("unoptimized", "optimized"):
        cases = reference(root / opt, opt == "optimized")
        results[opt] = observe(root / (opt + "-abi"), root / opt, cases,
                               args.prefix.resolve(), args.mode, True)
        print(opt, results[opt]["counts"], results[opt]["failures"])
    write(root / "results.json", results)
    return int(any(group["first_failure"] for group in results.values()))


if __name__ == "__main__":
    raise SystemExit(main())
