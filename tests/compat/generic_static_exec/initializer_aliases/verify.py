"""Compare cross-image initializer exception identity with .NET 10.0.14."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

FX = "10.0.14"
SDK = "10.0.403"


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
        run(work, dotnet, csc, "/noconfig", "/nologo", "/nostdlib+", "/deterministic+", "/langversion:14",
            "/optimize+", "/warnaserror+", "/target:exe" if entry else "/target:library", f"/out:{target}",
            *(f"/r:{path}" for path in refs), *inputs, source / (name + ".cs"))
        return target

    for mode in ("class", "module"):
        folder = work / mode
        folder.mkdir(parents=True, exist_ok=True)
        flags = ("/define:MODULE",) if mode == "module" else ()
        store = compile_image(folder, "Source", *flags)
        transit = compile_image(folder, "Transit", f"/r:{store}", *flags)
        if mode == "class":
            client = compile_image(folder, "Client", f"/r:{store}", f"/r:{transit}")
            oracle = compile_image(folder, "Oracle", f"/r:{client}", entry=True)
            config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App",
                                                                        "version": FX}}}
            oracle.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
        else:
            for path in ("Client.dll", "Oracle.dll", "Oracle.runtimeconfig.json"):
                shutil.copyfile(work / "class" / path, folder / path)
        for first in range(3):
            rows = run(folder, dotnet, "--fx-version", FX, folder / "Oracle.dll", str(first))
            print("Microsoft .NET", FX, SDK, mode, first, rows.splitlines(), flush=True)
            (folder / f"{first}.txt").write_text(rows + "\n", encoding="utf-8")


def replay(work, native):
    for mode in ("class", "module"):
        folder = work / mode
        traces = [folder / f"{first}.txt" for first in range(3)]
        for first, trace in enumerate(traces):
            cause = 1 if mode == "class" else 2
            # Six alias comparisons and a disjoint bit for the original type.
            mask = 63 | (cause << 6)
            expected = [f"Prime {first} {cause}"]
            for offset in range(3):
                route = (first + offset) % 3
                expected.extend((f"Compare {route} {mask}", f"Prime {route} {cause}"))
            if trace.read_text(encoding="utf-8").splitlines() != expected:
                raise RuntimeError(f"invalid reference trace {trace}")
        result = run(work, native, folder / "Source.dll", folder / "Transit.dll", folder / "Client.dll", *traces)
        if result != "Alias contexts=3 rows=21 retry=1 reset=1 denied=1":
            raise RuntimeError(result)
        print("NovaCLR", mode, result, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent / "cases")
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True)
    if args.replay:
        replay(args.replay.resolve(strict=True), native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-initializer-aliases-") as folder:
            work = Path(folder).resolve()
            reference(work, args.source.resolve(strict=True))
            replay(work, native)
