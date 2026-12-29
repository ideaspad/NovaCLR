"""Check all same-type integer CreateChecked bodies on Windows x64.

In x64 Developer PowerShell, set $repo and $lib to the absolute source root
and matching novaclr.lib. From an empty output directory run

cl /nologo /std:c++17 /MD /O2 /W4 /WX /utf-8 /EHsc /I"$repo/src" /I"$repo/docs/contracts" `
    "$repo/src/vm/typed/static_interface_target.cpp" "$repo/src/vm/typed/linked_conversion.cpp" `
    "$repo/tests/compat/bcl_audit/conversion_widths.cpp" $lib /Feconversion_widths.exe
python -B "$repo/tests/compat/bcl_audit/conversion_widths.py" --host ./conversion_widths.exe --out NEW

Add /DNOVACLR_BCL_AUDIT to verify nested managed edges. The runner accepts
multiple executables after --host so both can use the same fresh reference.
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
    source = Path(__file__).resolve().with_name("ConversionOracle.cs.in")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "Oracle.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-warnaserror+", "-out:Oracle.dll", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                    source], cwd=out, check=True, timeout=180)
    rows = out / "oracle.tsv"
    with rows.open("xb") as data:
        subprocess.run([dotnet, "Oracle.dll"], stdout=data, cwd=out, check=True, timeout=180)
    with rows.open("rb") as data:
        if sum(1 for _ in data) != 198832:
            raise ValueError("incomplete reference")
    for index, host in enumerate(args.host):
        report = out / f"native-{index}.txt"
        with report.open("xb") as data:
            subprocess.run([host.resolve(), core, rows], stdout=data, cwd=out, check=True, timeout=300)
        lines = report.read_text(encoding="utf-8").splitlines()
        if len(lines) != 12 or lines[-1] != "PASS 11 closures, 198832 CLR results, 4 wrong local types":
            raise ValueError(f"incomplete native results in {report}")
        print(host.name, lines[-1])
    check_files(runtime, {core.name: IMAGES[core.name]})
    with (out / "sha256.txt").open("x", encoding="utf-8") as manifest:
        for path in [core, source, rows, out / "Oracle.dll", *args.host, *sorted(out.glob("native-*.txt"))]:
            with path.open("rb") as data:
                print(hashlib.file_digest(data, "sha256").hexdigest(), path.name, file=manifest)


if __name__ == "__main__":
    main()
