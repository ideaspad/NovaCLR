"""Compare rectangular class/interface arrays with .NET 10.0.14."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
METHODS = ("Dispatch", "Contract", "Interior", "Covariant", "Invariant",
           "Bounds", "ExactBounds", "Identity", "Bounded", "BoundedAlias", "Reflection",
           "VariableBound", "RankLimit", "Clone", "Cursor", "NullAndCast")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def invoke(work, label, *args):
    cp = subprocess.run(args, cwd=work, encoding="utf-8", errors="replace", capture_output=True, timeout=240)
    (work / (label + ".out")).write_text(cp.stdout, encoding="utf-8")
    (work / (label + ".err")).write_text(cp.stderr, encoding="utf-8")
    if cp.returncode:
        raise RuntimeError(f"{label} exited {cp.returncode}\n{cp.stdout}\n{cp.stderr}")
    return cp.stdout.splitlines()


def prepare(work, root, source):
    work.mkdir(exist_ok=True, parents=True)
    entry = work / "ReferenceMatrix.dll"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    invoke(work, "csc", "dotnet", csc, "/nologo", "/noconfig", "/nostdlib+", "/langversion:14",
           "/optimize+", "/deterministic+", "/warnaserror+", "/target:exe", f"/out:{entry}",
           *(f"/r:{path}" for path in sorted(refs.glob("*.dll"))), source)
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    entry.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows = invoke(work, "reference", "dotnet", "--fx-version", FX, entry)
    print("Microsoft .NET", *rows, sep="\n", flush=True)
    print("SHA-256", hashlib.sha256(entry.read_bytes()).hexdigest(), flush=True)
    if rows[:1] != [FX] or len(rows) != len(METHODS) + 1:
        raise ValueError(f"incomplete .NET trace {rows}")
    for method, line in zip(METHODS, rows[1:]):
        owner, name, *values = line.split("\t")
        if owner != "ReferenceMatrix.Cases" or name != method or len(values) != len(INPUTS):
            raise ValueError(f"incomplete .NET trace {line}")
        if [int(v) for v in values] != [x ^ 15 for x in INPUTS]:
            raise ValueError(f"unexpected .NET behavior {line}")
    (work / "trace.tsv").write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")


def verify(work, root, host, checks=None):
    framework = root / "shared/Microsoft.NETCore.App" / FX
    rows = invoke(work, host.stem, host, "--load", framework / "System.Runtime.dll",
                  "--load", framework / "System.Private.CoreLib.dll", work / "ReferenceMatrix.dll", work / "trace.tsv")
    expected = [f"PASS ReferenceMatrix.Cases::{method} 5" for method in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0")
    if rows != expected:
        raise ValueError(f"incomplete NovaCLR trace {rows}")
    print(*rows, sep="\n", flush=True)
    if checks:
        rows = invoke(work, "checks", checks, work / "ReferenceMatrix.dll",
                      framework / "System.Runtime.dll", framework / "System.Private.CoreLib.dll")
        expected = [method + " rejected changed matrix rank and element, restored and executed"
                    for method in ("Interior", "Dispatch", "Contract")]
        if rows != expected:
            raise ValueError(f"incomplete verifier checks {rows}")
        print(*rows, sep="\n", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=HERE / "ReferenceMatrix.cs")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--dotnet-root", type=Path)
    parser.add_argument("--checks", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--plain", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    args = parser.parse_args()
    if bool(args.plain) != bool(args.checks):
        parser.error("--plain and --checks must be used together")
    root = args.dotnet_root.resolve(strict=True) if args.dotnet_root else Path(shutil.which("dotnet")).resolve().parent
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="novaclr-reference-matrix-"))
    print("Test inputs", work, flush=True)
    prepare(work, root, args.source.resolve(strict=True))
    if args.plain:
        verify(work, root, args.plain.resolve(strict=True), args.checks.resolve(strict=True))
    if not args.output:
        shutil.rmtree(work)
