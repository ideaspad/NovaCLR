"""Build a .NET 10.0.14 reference or replay closed Half MethodSpecs.

From an x64 Developer PowerShell with a matching freshly built library,
compile half_shapes.cpp with /std:c++17 /MD /O2 /W4 /WX /EHsc /utf-8
/bigobj, include src and docs/contracts, and link the library. Use fresh
directories for each of the following commands.

python -B half_shapes.py --out REF --reference-only
python -B half_shapes.py --out RUN --replay REF --host plain.exe audit.exe
"""

import argparse
import json
from pathlib import Path
import shutil
import subprocess

from half_conversions import FILES, PATCH, SDK, check_files, sha

INPUTS = {"HalfShapes.cs", "HalfShapes.dll", "oracle.tsv"}


def build(dotnet, out, source):
    root = dotnet.parent
    (out / "HalfShapes.cs").write_bytes(source)
    csc = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "HalfShapes.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, csc, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:HalfShapes.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "HalfShapes.cs"],
                   cwd=out, check=True, timeout=300)
    with (out / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "HalfShapes.dll"], cwd=out, stdout=stream, check=True, timeout=120)
    inputs = {name: sha(out / name) for name in sorted(INPUTS)}
    (out / "inputs.json").write_text(json.dumps(inputs, indent=2), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path, nargs="+")
    mode.add_argument("--reference-only", action="store_true")
    args = parser.parse_args()
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, FILES)
    out = args.out.resolve()
    out.mkdir(parents=True)
    source = Path(__file__).with_name("HalfShapes.cs.in").read_bytes()
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        build(dotnet, out, source)
    inputs = json.loads((data / "inputs.json").read_text(encoding="utf-8"))
    if set(inputs) != INPUTS or (data / "HalfShapes.cs").read_bytes() != source:
        raise ValueError("unexpected oracle source or files")
    check_files(data, inputs)
    rows = (data / "oracle.tsv").read_text(encoding="ascii").splitlines()
    cases = {}
    errors = 0
    for line in rows:
        name, method, target, x, result = line.split()
        if int(method) >> 24 != 6 or int(target) >> 24 != 6:
            raise ValueError("unexpected MethodDef")
        cases.setdefault((name, method, target), set()).add(int(x))
        errors += result == "overflow"
    if len(rows) != 640 or len(cases) != 20 or not errors or any(len(xs) != 32 for xs in cases.values()):
        raise ValueError("incomplete Half shapes")
    summary = f"roots={len(cases)} inputs={len(rows)} overflow={errors}"
    print("Microsoft .NET", PATCH, summary)
    for i, exe in enumerate(args.host or []):
        report = out / f"native-{i}.txt"
        with report.open("xb") as stream:
            subprocess.run([exe.resolve(), data / "HalfShapes.dll", runtime / "System.Runtime.dll",
                            runtime / "System.Private.CoreLib.dll", data / "oracle.tsv"],
                           stdout=stream, check=True, timeout=360)
        line = report.read_text(encoding="utf-8").strip()
        if not line.startswith("PASS " + summary + " "):
            raise ValueError("incomplete ABI comparison")
        print(exe.name, line)
        evidence = {"assemblies": FILES, "oracle": inputs, "host": sha(exe), "report": sha(report)}
        (out / f"native-{i}.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")
    check_files(data, inputs)
    check_files(runtime, FILES)


if __name__ == "__main__":
    main()
