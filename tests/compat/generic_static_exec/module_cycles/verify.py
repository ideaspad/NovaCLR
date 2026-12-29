"""Exercise mutual module initializers across registered assemblies."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

FX = "10.0.14"
SDK = "10.0.403"
CASES = ("methods", "fields", "methods_only", "module_fault", "call_fault")


def run(work, *args):
    result = subprocess.run(args, cwd=work, capture_output=True, encoding="utf-8", errors="replace", timeout=180)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exit {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.strip()


def reference(work, source):
    host = shutil.which("dotnet")
    if not host:
        raise RuntimeError("missing dotnet host")
    dotnet = Path(host).resolve()
    csc = dotnet.parent / f"sdk/{SDK}/Roslyn/bincore/csc.dll"
    pack = dotnet.parent / f"packs/Microsoft.NETCore.App.Ref/{FX}/ref/net10.0"
    refs = sorted(pack.glob("*.dll"))
    if not refs or not csc.is_file():
        raise RuntimeError("missing .NET 10 SDK or reference pack")

    def compile_image(folder, name, *inputs, entry=False):
        target = folder / (name + ".dll")
        folder.mkdir(parents=True, exist_ok=True)
        unit = "Cycle.cs" if name in ("CycleA", "CycleB") else name + ".cs"
        run(work, dotnet, csc, "/noconfig", "/nologo", "/nostdlib+", "/deterministic+", "/langversion:14",
            "/optimize+", "/warnaserror+", "/target:exe" if entry else "/target:library", f"/out:{target}",
            *(f"/r:{path}" for path in refs), *inputs, source / unit)
        return target

    # Roslyn needs an initial public surface to produce the two-way AssemblyRefs.
    # Neither runtime ever sees the stub.
    stub = compile_image(work / "stub", "CycleB", "/define:STUB")
    for mode in CASES:
        folder = work / mode
        if mode in ("methods", "fields", "methods_only"):
            flags = "/define:LEFT" if mode == "methods" else "/define:LEFT;" + mode.upper()
            left = compile_image(folder, "CycleA", f"/r:{stub}", flags)
        else:
            folder.mkdir(parents=True, exist_ok=True)
            left = folder / "CycleA.dll"
            shutil.copyfile(work / "methods/CycleA.dll", left)
        flags = () if mode == "methods" else ("/define:" + mode.upper(),)
        right = compile_image(folder, "CycleB", f"/r:{left}", *flags)
        if mode == "methods":
            client = compile_image(folder, "Client", f"/r:{left}", f"/r:{right}")
            oracle = compile_image(folder, "Oracle", f"/r:{client}", entry=True)
            config = {"runtimeOptions": {"tfm": "net10.0",
                                         "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
            oracle.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
        else:
            for path in ("Client.dll", "Oracle.dll", "Oracle.runtimeconfig.json"):
                shutil.copyfile(work / "methods" / path, folder / path)
        for first in ("left", "right"):
            rows = run(folder, dotnet, "--fx-version", FX, folder / "Oracle.dll", first)
            print("Microsoft .NET", FX, SDK, mode, first, rows.splitlines()[1:4], flush=True)
            (folder / (first + ".txt")).write_text(rows + "\n", encoding="utf-8")
    compile_image(work / "denied", "CycleB", f"/r:{work / 'methods/CycleA.dll'}", "/define:DENIED")


def replay(work, native, checks):
    for mode in CASES:
        folder = work / mode
        for first in ("left", "right"):
            trace = folder / (first + ".txt")
            rows = [line.split() for line in trace.read_text(encoding="utf-8").splitlines()]
            if len(rows) != 11 or any(len(row) != 4 for row in rows):
                raise RuntimeError(f"bad row count or shape in {trace}")
            if rows[1][0] != first.capitalize() + "Type" or rows[0][0] != "Plain" or rows[-1][0] != "Plain":
                raise RuntimeError(f"bad access order in {trace}")
            failed = set()
            if mode == "module_fault":
                failed = {"Left", "Right"} if first == "left" else {"Right"}
            if mode == "call_fault":
                failed = {"Left", "Right"} if first == "right" else {"Left"}
            for name, _, status, value in rows:
                fault = any(side in name for side in failed)
                if status != ("6" if fault else "0") or (fault and value != "111111"):
                    raise RuntimeError(f"unexpected reference fault in {trace}")
            result = run(work, native, folder / "CycleA.dll", folder / "CycleB.dll",
                         folder / "Client.dll", trace, first)
            if result != "ModuleCycle contexts=3 rows=33 stale=2 recovered=1":
                raise RuntimeError(result)
            print("NovaCLR", mode, first, result, flush=True)
    result = run(work, checks, work / "methods/Client.dll", work / "methods/CycleA.dll",
                 work / "methods/CycleB.dll", work / "module_fault/CycleB.dll",
                 work / "call_fault/CycleB.dll", work / "denied/CycleB.dll")
    if result != "ModuleCycle guards=2 faults=4 stale=1 alias=1 missing=1 forged=2 denied=1 limits=2":
        raise RuntimeError(result)
    print("NovaCLR", result, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--checks", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent / "cases")
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True)
    checks = args.checks.resolve(strict=True)
    if args.replay:
        replay(args.replay.resolve(strict=True), native, checks)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-module-cycles-") as folder:
            work = Path(folder).resolve()
            reference(work, args.source.resolve(strict=True))
            replay(work, native, checks)
