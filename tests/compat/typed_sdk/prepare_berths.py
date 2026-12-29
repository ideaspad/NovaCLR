"""Build the synthetic C# 14 berth fixtures and run the separate Microsoft .NET oracle."""
from pathlib import Path
import shutil

import orders
from run import matrix, sdk

HERE = Path(__file__).resolve().parent
SOURCE = HERE / "berths"
VERSION = "10.0.403"
LIBRARIES = ("DockClock", "BerthTariffs", "HarborDesk")
PROJECTS = (*LIBRARIES, "Oracle")
IMAGES = tuple(name + ".dll" for name in LIBRARIES)


def sources():
    return {name + ".cs": matrix.digest(SOURCE / (name + ".cs")) for name in PROJECTS}


def prepare(out):
    sdk.require(not out.is_relative_to(orders.run.ROOT), "choose an output outside the checkout")
    dotnet = shutil.which("dotnet")
    sdk.require(dotnet, "dotnet.exe must be on PATH")
    out.mkdir(parents=True)
    root = Path(dotnet).parent
    compiler = root / "sdk" / VERSION / "Roslyn/bincore/csc.dll"
    reference = root / "packs/Microsoft.NETCore.App.Ref" / orders.RUNTIME / "ref/net10.0"
    before = sources()
    for name in before:
        shutil.copyfile(SOURCE / name, out / name)
    for i, name in enumerate(PROJECTS):
        args = ["-noconfig", "-nologo", "-nostdlib+", "-langversion:14.0", "-deterministic+",
                "-warnaserror+", "-optimize+", "-platform:anycpu", "-out:" + name + ".dll",
                "-reference:" + str(reference / "System.Runtime.dll")]
        if i:
            args.append("-reference:" + PROJECTS[i - 1] + ".dll")
        if name == "Oracle":
            args += ["-target:exe", "-reference:" + str(reference / "System.Console.dll")]
        else:
            args += ["-target:library"]
        sdk.run(out, root / "dotnet.exe", compiler, *args, name + ".cs", timeout=180)
        print(name + ".dll", matrix.digest(out / (name + ".dll")), flush=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {
        "name": "Microsoft.NETCore.App", "version": orders.RUNTIME}}}
    (out / "Oracle.runtimeconfig.json").write_bytes(sdk.encode(config))
    rows = sdk.run(out, root / "dotnet.exe", "--fx-version", orders.RUNTIME, "Oracle.dll").splitlines()
    sdk.require(rows and rows[0] == orders.RUNTIME, "wrong reference runtime")
    records = [line.split("\t") for line in rows[1:]]
    sdk.require(len(records) == 30 and all(len(row) == 3 for row in records), "incomplete oracle")
    sdk.require([i for i, r in enumerate(records) if r[1].startswith("System.")] == [2, 4],
                "exception positions drift")
    output = {"oracle.tsv": rows[1:], "requests.txt": [r[0] for r in records]}
    for name, lines in output.items():
        (out / name).write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    sdk.require(before == sources() == {f: matrix.digest(out / f) for f in before}, "source drift")
    record = {"sdk": VERSION, "runtime": orders.RUNTIME, "compiler_sha256": matrix.digest(compiler),
              "executor": "Microsoft .NET", "source_sha256": before,
              "inputs_sha256": {f: matrix.digest(out / f) for f in (*IMAGES, "requests.txt")},
              "oracle_sha256": matrix.digest(out / "oracle.tsv"), "rows": len(records)}
    (out / "reference.json").write_bytes(sdk.encode(record))
    print("reference.json", matrix.digest(out / "reference.json"))
