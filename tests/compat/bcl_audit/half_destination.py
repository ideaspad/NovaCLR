"""Generate or replay Single/Int32 to Half conversion cases.

From x64 Developer PowerShell compile half_destination.cpp against the
fresh static library with /MD /O2 /std:c++17 /bigobj /utf-8 /W4 /WX /EHsc,
including src and docs/contracts. For an audit library also define
NOVACLR_BCL_AUDIT and NOVACLR_PRIORITY_TRACE. Use fresh output directories.

python -B half_destination.py --out REF --reference-only
python -B half_destination.py --out RUN --replay REF --host plain.exe audit.exe
"""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files

RUNTIME = {
    "System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"],
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
}
INPUTS = {"HalfDestination.cs", "HalfDestination.dll", "single.tsv", "int.tsv"}
CASES = {"Single": 274444, "Int": 131077}


def sha(file):
    with file.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def reference(dotnet, out, source):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    (out / "HalfDestination.cs").write_bytes(source)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "HalfDestination.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:HalfDestination.dll",
                    *["-r:" + str(path) for path in sorted(refs.glob("*.dll"))], "HalfDestination.cs"],
                   cwd=out, check=True, timeout=300)
    with (out / "methods.txt").open("xb") as stream:
        subprocess.run([dotnet, "HalfDestination.dll", "."], cwd=out, stdout=stream, check=True, timeout=180)
    files = {name: sha(out / name) for name in sorted(INPUTS)}
    (out / "inputs.json").write_text(json.dumps(files, indent=2), encoding="ascii")


def validate(data, source):
    files = json.loads((data / "inputs.json").read_bytes())
    if set(files) != INPUTS or (data / "HalfDestination.cs").read_bytes() != source:
        raise ValueError("unexpected reference source or file list")
    check_files(data, files)
    for tag, size in CASES.items():
        counts = {"zero": 0, "negative-zero": 0, "nan": 0, "infinity": 0, "finite": 0}
        prior = None
        with (data / (tag.lower() + ".tsv")).open(encoding="ascii") as stream:
            for line in stream:
                x, checked, saturated, truncated = map(int, line.split())
                if not -(2 ** 31) <= x < 2 ** 31 or (prior is not None and x <= prior):
                    raise ValueError(f"unexpected or duplicate input {x}")
                prior = x
                if not 0 <= checked <= 65535 or checked != saturated or checked != truncated:
                    raise ValueError(f"unexpected {tag} mode result at {x}")
                if checked == 0:
                    counts["zero"] += 1
                elif checked == 0x8000:
                    counts["negative-zero"] += 1
                elif checked & 0x7fff == 0x7c00:
                    counts["infinity"] += 1
                elif checked & 0x7fff > 0x7c00:
                    counts["nan"] += 1
                else:
                    counts["finite"] += 1
        if sum(counts.values()) != size or not counts["infinity"] or (tag == "Single" and not all(counts.values())):
            raise ValueError(f"incomplete reference for {tag}")
        print("Microsoft .NET", PATCH, tag, counts, flush=True)
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--replay", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path, nargs="+")
    mode.add_argument("--reference-only", action="store_true")
    args = parser.parse_args()
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    out = args.out.resolve()
    out.mkdir(parents=True)
    data = args.replay.resolve() if args.replay else out
    source = Path(__file__).with_name("HalfDestination.cs.in").read_bytes()
    if not args.replay:
        reference(dotnet, out, source)
    files = validate(data, source)
    for i, exe in enumerate(args.host or []):
        report = out / f"native-{i}.txt"
        with report.open("xb") as stream:
            subprocess.run([exe.resolve(), data / "HalfDestination.dll", runtime / "System.Runtime.dll",
                            runtime / "System.Private.CoreLib.dll", data / "single.tsv", data / "int.tsv"],
                           stdout=stream, check=True, timeout=900)
        lines = report.read_text(encoding="ascii").splitlines()
        expected = [f"{kind}{mode} rows={size} differences=0" for kind, size in CASES.items()
                    for mode in ("Checked", "Saturating", "Truncating")]
        if lines[-6:] != expected or not any(line.startswith("controls ") for line in lines):
            raise ValueError("incomplete ABI report")
        print(exe.name, "\n".join(lines), flush=True)
        evidence = {"images": RUNTIME, "inputs": files, "host": sha(exe), "report": sha(report)}
        (out / f"native-{i}.json").write_text(json.dumps(evidence, indent=2), encoding="ascii")
    check_files(data, files)
    check_files(runtime, RUNTIME)


if __name__ == "__main__":
    main()
