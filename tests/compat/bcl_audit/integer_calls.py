"""Differential ABI test of direct and constrained numeric calls, Windows x64.
In an empty x64 Developer PowerShell directory, set $repo to the source
root and $lib to the matching Release novaclr.lib. Build both observers
against that library, recompiling the two audited units for the second.

$test="$repo/tests/compat/bcl_audit"
$opts=@("/nologo","/MD","/O2","/EHsc","/bigobj","/std:c++17","/utf-8",
        "/W4","/WX","/I$repo/src","/I$repo/docs/contracts")
cl @opts "$test/integer_calls.cpp" $lib /Feplain.exe
cl @opts /DNOVACLR_BCL_AUDIT /DNOVACLR_PRIORITY_TRACE "$repo/src/vm/typed/execute.cpp" `
    "$repo/src/vm/typed/linked_conversion.cpp" "$test/integer_calls.cpp" $lib /Feaudit.exe
python -B "$test/integer_calls.py" --host ./plain.exe ./audit.exe --out NEW --matrix

Omit --matrix to run the compact suite. The full version adds public i32
wrappers for all scalar pairs and checks the actual CoreLib implementation
token against an independent interface map. Use checked_cross.py --floating
to compare the full storage bits without reducing the final result to i32.
"""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


def matrix_source():
    """Generate i32 entry points for all 13 x 13 x 3 constrained scalar pairs."""
    names = ("char", "sbyte", "byte", "short", "ushort", "int", "uint", "long", "ulong",
             "float", "double", "nint", "nuint")
    lines = ["public static partial class IntegerCalls", "{"]
    for source in names:
        # Include finite fractions, infinities and NaN without relying on
        # additional framework methods in the caller's managed call graph.
        argument = {"float": "(x == 0 ? 0f / (float)x : x + 0.75f)",
                    "double": "(x == 0 ? 1d / x : x - 0.75d)"}.get(source, f"({source})x")
        for destination in names:
            calls = (f"Check<{source}, {destination}>", f"Saturate<{source}, {destination}>",
                     f"Target<{destination}>.Truncate<{source}>")
            for mode, method in enumerate(calls):
                name = f"Case{mode}_{source}_{destination}"
                lines.append(f"    public static int {name}(int x) => unchecked((int){method}({argument}));")
    return "\n".join([*lines, "}", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, nargs="+", required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--matrix", action="store_true", help="include all 507 scalar combinations")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet")
    root = Path(dotnet).resolve().parent
    runtime = root / "shared/Microsoft.NETCore.App" / PATCH
    inputs = {
        "System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"],
        "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
    }
    check_files(runtime, inputs)
    csc = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    build = [dotnet, csc, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+", "-warnaserror+",
             *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    folder = Path(__file__).resolve().parent
    sources = [folder / f"{name}.cs.in" for name in ("IntegerCalls", "IntegerOracle")]
    extra = []
    if args.matrix:
        extra.append(out / "Matrix.cs")
        extra[0].write_text(matrix_source(), encoding="utf-8")
    for name, flags in [("IntegerCalls", ["-target:library", *extra]), ("IntegerOracle", ["-r:IntegerCalls.dll"])]:
        subprocess.run([*build, *flags, f"-out:{name}.dll", folder / f"{name}.cs.in"],
                       check=True, cwd=out, timeout=180)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "IntegerOracle.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows = out / "oracle.tsv"
    with rows.open("xb") as data:
        subprocess.run([dotnet, "IntegerOracle.dll"], check=True, cwd=out, stdout=data, timeout=180)
    paths = [runtime / name for name in inputs]
    for index, host in enumerate(args.host):
        result = out / f"native-{index}.txt"
        with result.open("xb") as data:
            flags = ["--matrix"] if args.matrix else []
            subprocess.run([host.resolve(), "IntegerCalls.dll", *paths, rows, *flags], check=True,
                           cwd=out, stdout=data, timeout=900 if args.matrix else 300)
        lines = result.read_text(encoding="utf-8").splitlines()
        if len(lines) != 3 or not lines[-1].startswith("PASS "):
            raise RuntimeError(f"incomplete result in {result}")
        print(host.name, *lines, sep="\n")
    check_files(runtime, inputs)
    with (out / "sha256.txt").open("x", encoding="utf-8") as manifest:
        for path in [*paths, *sources, *extra, out / "IntegerCalls.dll", out / "IntegerOracle.dll", rows,
                     *args.host, *sorted(out.glob("native-*.txt"))]:
            with path.open("rb") as data:
                print(hashlib.file_digest(data, "sha256").hexdigest(), path.name, file=manifest)


if __name__ == "__main__":
    main()
