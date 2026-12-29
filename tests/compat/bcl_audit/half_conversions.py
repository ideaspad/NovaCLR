"""Generate or replay exhaustive Half-source INumberBase conversion cases.

From x64 Developer PowerShell with a matching, freshly built static library,
compile half_conversions.cpp with /std:c++17 /MD /O2 /bigobj /W4 /WX /utf-8
/EHsc, include src and docs/contracts, and link the library. Then run

python -B half_conversions.py --out REF --reference-only
python -B half_conversions.py --out RUN --replay REF --host ./half.exe

Both directories must be new. --replay reads the PE and reference bytes
directly and never starts the installed .NET runtime.

For public ABI coverage, compile half_abi.cpp with the same options, pass
--abi both when generating the reference and replaying it, and use the ABI
host.  The extra roots observe high and low words of 64-bit results.
"""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files

FILES = {
    "System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"],
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
}
INPUTS = {"HalfConversions.cs", "HalfConversions.dll", "oracle.bin"}
CASES = {(kind, mode) for kind in (8, 9, 10, 11, 12, 24, 25) for mode in range(3)}
CASES.update((kind, 0) for kind in range(3, 8))
DOMAIN = 65536


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def generate(dotnet, out, source):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    (out / "HalfConversions.cs").write_bytes(source)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "HalfConversions.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:HalfConversions.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "HalfConversions.cs"],
                   cwd=out, check=True, timeout=300)
    with (out / "oracle.bin").open("xb") as stream:
        subprocess.run([dotnet, "HalfConversions.dll"], stdout=stream, cwd=out, check=True, timeout=300)
    files = {name: sha(out / name) for name in sorted(INPUTS)}
    (out / "inputs.json").write_text(json.dumps(files, indent=2), encoding="utf-8")


def validate(data, source):
    files = json.loads((data / "inputs.json").read_text(encoding="utf-8"))
    if set(files) != INPUTS or (data / "HalfConversions.cs").read_bytes() != source:
        raise ValueError("unexpected oracle source or files")
    check_files(data, files)
    reference = (data / "oracle.bin").read_bytes()
    row = struct.Struct("<BBIIIII")
    if reference[:4] != b"FLAH" or len(reference) != 8 + len(CASES) * (row.size + 9 * DOMAIN):
        raise ValueError("truncated reference")
    counts = {}
    offset = 8
    for _ in CASES:
        tag, mode, root, caller, operand, slot, target = row.unpack_from(reference, offset)
        offset += row.size
        status = reference[offset:offset + DOMAIN * 9:9]
        offset += DOMAIN * 9
        if ((tag, mode) in counts or (tag, mode) not in CASES or not set(status) <= {0, 6}
                or any(token >> 24 != 6 for token in (root, caller, slot, target)) or operand >> 24 != 43):
            raise ValueError("unexpected oracle row")
        counts[tag, mode] = status.count(6)
    if not sum(counts.values()) or any(value for (_, mode), value in counts.items() if mode):
        raise ValueError("missing or misplaced checked overflow")
    return files, counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--abi", action="store_true")
    parser.add_argument("--replay", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path, nargs="+")
    mode.add_argument("--reference-only", action="store_true")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, FILES)
    source = Path(__file__).with_name("HalfConversions.cs.in").read_bytes()
    if args.abi:
        source += b"\n" + Path(__file__).with_name("HalfAbi.cs.in").read_bytes()
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        generate(dotnet, data, source)
    files, counts = validate(data, source)
    totals = f"closures={len(CASES)} inputs={DOMAIN * len(CASES)} overflow={sum(counts.values())}"
    print("Microsoft .NET", PATCH, totals)
    if args.abi:
        totals += f" abi_inputs={DOMAIN * (len(CASES) + 12)}"
    for i, exe in enumerate(args.host or []):
        report = out / f"native-{i}.txt"
        with report.open("xb") as stream:
            subprocess.run([exe.resolve(), data / "HalfConversions.dll", runtime / "System.Runtime.dll",
                            runtime / "System.Private.CoreLib.dll", data / "oracle.bin"],
                           stdout=stream, cwd=out, check=True, timeout=1500)
        lines = report.read_text(encoding="utf-8").splitlines()
        if len(lines) != len(counts) + 1 or not lines[-1].startswith("PASS " + totals + " "):
            raise ValueError("incomplete native comparison")
        rows = [tuple(map(int, line.split())) for line in lines[:-1]]
        if {(tag, mode): errors for tag, mode, errors, _, _ in rows} != counts:
            raise ValueError("native conversion coverage mismatch")
        if args.abi and any(n != (2 if tag in (10, 11, 24, 25) else 1) for tag, _, _, _, n in rows):
            raise ValueError("incomplete ABI word coverage")
        print(exe.name, lines[-1])
        evidence = {"assemblies": FILES, "oracle": files, "host": sha(exe), "report": sha(report)}
        (out / f"native-{i}.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")
    check_files(runtime, FILES)
    check_files(data, files)


if __name__ == "__main__":
    main()
