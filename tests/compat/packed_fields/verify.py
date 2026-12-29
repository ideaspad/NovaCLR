"""Compare packed and explicitly overlaid value fields with Microsoft .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

FX = "10.0.14"
HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CHECKS = ("Sizes", "Offsets", "CopyPacked", "SignedViews", "WideAndNarrow")
STORES = ("ByteStore", "WordStore")


def run(folder, label, *command, tier=None, code=0):
    ignored = {"platform", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignored}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    process = subprocess.run(command, env=env, cwd=folder, timeout=180, capture_output=True,
                             encoding="utf-8", errors="replace")
    for suffix, content in (("out", process.stdout), ("err", process.stderr)):
        (folder / f"{label}.{suffix}").write_text(content, encoding="utf-8")
    if process.returncode != code:
        raise RuntimeError(f"{label} exited {process.returncode}\n{process.stdout}\n{process.stderr}")
    return process.stdout.splitlines(), process.stderr.splitlines()


def signed(bits, width):
    sign = 1 << (width - 1)
    return ((bits & (2 * sign - 1)) ^ sign) - sign


def packed(x, width, offset):
    mask = (1 << width) - 1
    stored = (x ^ (1 << (width - 1))) & mask
    word = (0x76543210 & ~(mask << offset)) | (stored << offset)
    return signed(word, 32) ^ signed(stored, width)


def row(name, values):
    return "\t".join(["PackedFields", name, *map(str, values)])


def compare(folder, dll, host, names):
    expected = [row(name, [x ^ 15 for x in INPUTS]) for name in CHECKS]
    expected += [row("ByteStore", [packed(x, 8, 0) for x in INPUTS]),
                 row("WordStore", [packed(x, 16, 16) for x in INPUTS])]
    print(dll.name, hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    for tier in (0, 1):
        result, _ = run(folder, f"reference-{tier}", "dotnet", "--fx-version", FX, dll, tier=tier)
        if result != [FX, *expected, "TypeLoadException"]:
            raise ValueError(f"unexpected Microsoft .NET result for tier {tier}: {result}")
    rows = folder / "expected.tsv"
    rows.write_text("\n".join(result[1:-1][-len(names):]) + "\n", encoding="utf-8", newline="\n")
    if host:
        output, _ = run(folder, "native", host, dll, rows)
        passes = [f"PASS PackedFields::{name} 5" for name in names]
        passes.append(f"NovaCLR priority methods={len(names)} rows={5 * len(names)} exceptions=0")
        if output != passes:
            raise ValueError(f"unexpected native output {output}")
        print(output[-1], flush=True)


def reject(folder, dll, host, name, status, reason):
    rows = folder / f"{name}.tsv"
    rows.write_text(row(name, [0] * len(INPUTS)) + "\n", encoding="utf-8", newline="\n")
    output, errors = run(folder, name, host, dll, rows, code=1)
    faults = [f"PackedFields::{name} input={x} expected=0 actual=-2147483648 status={status}" for x in INPUTS]
    if (output != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or
            errors[::2] != faults or len(errors) != 2 * len(INPUTS) or
            any(reason not in line for line in errors[1::2])):
        raise ValueError(f"{name} rejection mismatch {output} {errors}")
    print(f"{name}: five rejections, status {status}, result sentinel unchanged", flush=True)


def verify(work, host):
    run(work, "build", "dotnet", "build", HERE / "PackedFields.csproj", "--artifacts-path", work,
        "-c", "Release", "-m:1", "--nologo")
    dll = work / "bin/PackedFields/release/PackedFields.dll"
    compare(work, dll, host, CHECKS + STORES)
    if host:
        reject(work, dll, host, "Overlap", 3, "managed reference overlaps scalar storage")

    # Drop only conv.i1 and conv.i2. The full I4 now reaches stfld, and
    # reading the overlapping word observes any accidental neighboring write.
    raw = dll.read_bytes()
    pattern = (rb"\x61(?P<conv>[\x67\x68])\x7d(?P<field>...\x04)"
               rb"\x06\x7b...\x04\x06\x7b(?P=field)\x61\x2a")
    matches = list(re.finditer(pattern, raw, re.DOTALL))
    if [match["conv"] for match in matches] != [b"\x67", b"\x68"]:
        raise ValueError("expected one signed byte and one signed word field store")
    folder = work / "raw"
    folder.mkdir()
    for suffix in (".deps.json", ".runtimeconfig.json"):
        shutil.copyfile(dll.with_suffix(suffix), folder / dll.with_suffix(suffix).name)
    direct = bytearray(raw)
    for match in matches:
        direct[match.start("conv")] = 0
    variant = folder / dll.name
    variant.write_bytes(direct)
    compare(folder, variant, host, STORES)

    if host:
        # Bad IL is a native verifier probe only. A narrow field address
        # cannot grant permission to read an entire Int32 at that offset.
        wrong = bytearray(raw)
        for match in matches:
            start = match.start("conv")
            code = b"\x26\x7c" + match["field"] + b"\x4a"
            wrong[start:match.end()-1] = code.ljust(match.end() - 1 - start, b"\0")
        invalid = work / "wrong-width.dll"
        invalid.write_bytes(wrong)
        for name in STORES:
            reject(work, invalid, host, name, 5, "unsupported integral value field access")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path, help="path to priority_plain")
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="keep artifacts in a fresh directory")
    args = parser.parse_args()
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="novaclr-packed-fields-")).resolve()
    try:
        verify(folder, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained inputs and results", folder, flush=True)
        raise
    if not args.output:
        shutil.rmtree(folder)
