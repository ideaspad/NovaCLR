"""Check scalar CreateChecked, saturation and truncation on Windows x64.

Set $repo and $lib to the source root and matching static library.
In an empty x64 Developer PowerShell output directory run

cl /nologo /std:c++17 /bigobj /MD /utf-8 /O2 /W4 /WX /EHsc /I"$repo/src" /I"$repo/docs/contracts" `
    "$repo/src/vm/typed/static_interface_target.cpp" "$repo/src/vm/typed/linked_conversion.cpp" `
    "$repo/tests/compat/bcl_audit/checked_cross.cpp" $lib /Fechecked_cross.exe
python -B "$repo/tests/compat/bcl_audit/checked_cross.py" --host ./checked_cross.exe --out NEW

Repeat with /DNOVACLR_BCL_AUDIT to check internal enter/return/throw/unwind
records. Both hosts can share a single fresh oracle using --host A.exe B.exe.
Add --modes to run all 121 pairs of each of CreateSaturating and
CreateTruncating as well as the original checked suite.
Add --floating to test Single and Double against the other scalar types.
"""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--host", type=Path, required=True, nargs="+")
    parser.add_argument("--modes", action="store_true",
                        help="also check all saturating and truncating integer conversions")
    parser.add_argument("--floating", action="store_true", help="also check all Single and Double pairs")
    args = parser.parse_args()
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet")
    root = Path(dotnet).resolve().parent
    runtime = root / "shared/Microsoft.NETCore.App" / PATCH
    compiler = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    core = runtime / "System.Private.CoreLib.dll"
    check_files(runtime, {core.name: IMAGES[core.name]})
    out = args.out.resolve()
    out.mkdir(parents=True)
    source = Path(__file__).resolve().with_name("CheckedIntegerOracle.cs.in")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "Oracle.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-warnaserror+", "-out:Oracle.dll", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                    source], cwd=out, check=True, timeout=180)
    artifacts = []
    suites = [("oracle.tsv", [], 34980, "native", "PASS 110 closures, 30010 values, 4970 overflows")]
    if args.modes:
        suites.append(("modes.tsv", ["--modes"], 76956, "modes", "PASS 242 closures, 76956 values, 0 overflows"))
    if args.floating:
        suites.append(("floating.tsv", ["--floating"], 111456, "floating", "PASS 144 closures, 107004 values, 4452 overflows"))
    for filename, flags, count, name, expected in suites:
        rows = out / filename
        with rows.open("xb") as data:
            subprocess.run([dotnet, "Oracle.dll", *flags], stdout=data, cwd=out, check=True, timeout=180)
        with rows.open("rb") as data:
            if sum(1 for _ in data) != count:
                raise ValueError(f"incomplete reference in {rows}")
        artifacts.append(rows)
        for index, host in enumerate(args.host):
            report = out / f"{name}-{index}.txt"
            with report.open("xb") as data:
                subprocess.run([host.resolve(), core, rows, *flags], stdout=data, cwd=out, check=True, timeout=300)
            lines = report.read_text(encoding="utf-8").splitlines()
            if len(lines) != 2 or lines[-1] != expected:
                raise ValueError(f"incomplete native results in {report}")
            artifacts.append(report)
            print(host.name, lines[-1])
    check_files(runtime, {core.name: IMAGES[core.name]})
    with (out / "sha256.txt").open("x", encoding="utf-8") as manifest:
        for path in [core, source, out / "Oracle.dll", *args.host, *artifacts]:
            with path.open("rb") as data:
                print(hashlib.file_digest(data, "sha256").hexdigest(), path.name, file=manifest)


if __name__ == "__main__":
    main()
