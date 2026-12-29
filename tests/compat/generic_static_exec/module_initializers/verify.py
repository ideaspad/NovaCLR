"""Exercise external module and closed owner initialization on the same image."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

FX = "10.0.14"
SDK = "10.0.403"
ORDERS = ("read", "generic", "store", "address", "graph", "local")


def run(work, *args):
    result = subprocess.run(args, cwd=work, capture_output=True, encoding="utf-8", errors="replace", timeout=180)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exit {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.strip()


def reference(work, source):
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / f"sdk/{SDK}/Roslyn/bincore/csc.dll"
    pack = dotnet.parent / f"packs/Microsoft.NETCore.App.Ref/{FX}/ref/net10.0"
    refs = sorted(pack.glob("*.dll"))
    if not refs or not csc.is_file():
        raise RuntimeError("missing .NET 10 SDK or reference pack")

    def compile_image(folder, name, *inputs, entry=False):
        target = folder / (name + ".dll")
        folder.mkdir(parents=True, exist_ok=True)
        run(work, dotnet, csc, "/noconfig", "/nologo", "/nostdlib+", "/deterministic+", "/langversion:14",
            "/optimize+", "/warnaserror+", "/target:exe" if entry else "/target:library", f"/out:{target}",
            *(f"/r:{path}" for path in refs), *inputs, source / (name + ".cs"))
        return target

    store = compile_image(work, "ReferenceStore")
    client = compile_image(work, "ReferenceClient", f"/r:{store}")
    oracle = compile_image(work, "Oracle", f"/r:{store}", f"/r:{client}", entry=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    runtime = oracle.with_suffix(".runtimeconfig.json")
    runtime.write_text(json.dumps(config), encoding="utf-8")
    for mode in ("fault", "denied"):
        compile_image(work / mode, "ReferenceStore", "/define:" + mode.upper())
    for path in (client, oracle, runtime):
        shutil.copyfile(path, work / "fault" / path.name)
    for mode in (*ORDERS, "fault"):
        entry = work / "fault" / oracle.name if mode == "fault" else oracle
        rows = run(work, dotnet, "--fx-version", FX, entry, mode)
        (work / (mode + ".txt")).write_text(rows + "\n", encoding="utf-8")
        print("Microsoft .NET", FX, "SDK", SDK, mode, len(rows.splitlines()), flush=True)


def replay(work, native, checks):
    client = work / "ReferenceClient.dll"
    for mode in (*ORDERS, "fault"):
        failed = mode == "fault"
        trace = work / (mode + ".txt")
        rows = trace.read_text(encoding="utf-8").splitlines()
        if len(rows) != (7 if failed else 15) or any(
                row.split()[3] != ("6" if failed else "0") for row in rows):
            raise RuntimeError("unexpected .NET trace for " + mode)
        store = (work / "fault" if failed else work) / "ReferenceStore.dll"
        result = run(work, native, store, client, trace, *(("fault",) if failed else ()))
        label = "FailedModule" if failed else "ExternalModule"
        if result != f"{label} contexts=2 rows={2 * len(rows)} stale=1":
            raise RuntimeError(result)
        print("NovaCLR", mode, result, flush=True)
    result = run(work, checks, client, work / "ReferenceStore.dll", work / "fault/ReferenceStore.dll",
                 work / "denied/ReferenceStore.dll")
    if result != "ExternalModule passive=2 generation=2 depth=1 rebuilt=2 cached=5 denied=1":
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
        with tempfile.TemporaryDirectory(prefix="novaclr-external-init-") as folder:
            work = Path(folder).resolve()
            reference(work, args.source.resolve(strict=True))
            replay(work, native, checks)
