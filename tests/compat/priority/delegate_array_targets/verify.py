"""Compare array-bound static delegates and their GC lifetimes with .NET 10."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


SDK = "10.0.403"
FX = "10.0.14"
SOURCE = Path(__file__).with_name("ArrayClosures.cs").resolve()
METHODS = ("General", "Exact", "Empty", "Wrong", "Nested", "Callback", "Replace")
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)


def run(work, *command):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    result = subprocess.run(command, cwd=work, capture_output=True, timeout=180, env=env)
    if result.returncode or result.stderr:
        raise ValueError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    return result.stdout.decode("utf-8").splitlines()


def prepare(work):
    folder, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
               if line.startswith(f"{SDK} [")]
    refs = folder.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    dll = work / "ArrayClosures.dll"
    run(work, "dotnet", folder / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+", "-target:exe",
        f"-out:{dll}", *(f"-r:{refs / (lib + '.dll')}" for lib in
                         ("System.Runtime", "System.Console", "System.Collections", "System.Reflection")), SOURCE)
    framework = {"name": "Microsoft.NETCore.App", "version": FX}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows = run(work, "dotnet", "--fx-version", FX, dll)
    values = "\t".join(str(x ^ 27) for x in INPUTS)
    if rows != [f"ArrayClosures\t{name}\t{values}" for name in METHODS]:
        raise ValueError(f"Unexpected .NET {FX} reference {rows}")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    return dll, cases


def check_trace(path):
    rows = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
    if {row[4] for row in rows} != {f"ArrayClosures::{name}" for name in METHODS}:
        raise ValueError("Incomplete delegate dispatch trace")
    # Each Replace call must publish two successive bindings to the same
    # static field and clear it once before collecting the second vector.
    writes = [(owner, token) for owner, _, op, token, root, _ in rows
              if root == "ArrayClosures::Replace" and op == "80"]
    field, = {token for _, token in writes}
    if writes != [(f"ArrayClosures::{method}", field) for _ in INPUTS for method in ("Bind", "Bind", "Consume")]:
        raise ValueError("Unexpected delegate retention order")
    # Nested has one direct external call, GC.Collect. Replace invokes the
    # same member three times per caller, separated by managed helper calls.
    calls = [(owner, token) for owner, _, op, token, _, _ in rows if op == "28"]
    collect, = {token for owner, token in calls if owner == "ArrayClosures::Nested" and token.startswith("0A")}
    if [owner for owner, token in calls if token == collect] != (
            ["ArrayClosures::Nested"] * len(INPUTS) + ["ArrayClosures::Replace"] * (3 * len(INPUTS))):
        raise ValueError("Unexpected collection order")
    conversions = [token for owner, token in calls if owner == "ArrayClosures::Callback" and token.startswith("2B")]
    if len(conversions) != len(INPUTS) or len(set(conversions)) != 1:
        raise ValueError("Missing Array.ConvertAll dispatch")


def verify(work, native, plain):
    dll, cases = prepare(work)
    trace = work / "dispatch.tsv"
    if plain and plain.samefile(native):
        raise ValueError("Expected distinct ordinary and trace hosts")
    for host in (plain, native):
        if host is None:
            continue
        out = run(work, host, dll, cases, *([trace] if host == native else []))
        expected = [f"PASS ArrayClosures::{name} {len(INPUTS)}" for name in METHODS]
        if out != [*expected, "NovaCLR priority methods=7 rows=35 exceptions=0"]:
            raise ValueError(f"Unexpected native output {out}")
        print(host.name, out[-1])
    check_trace(trace)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True)
    plain = args.plain and args.plain.resolve(strict=True)
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="delegate-array-targets-") as root:
            verify(Path(root), native, plain)
