"""Exercise hidden fields, base initializers and managed roots with the C11 scalar host."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
NAMES = ("ConstructorChain", "HiddenFields", "ShallowCopy", "ShortWrite", "AssociatedRoots", "NullFields")


def run(work, name, *args, tier=None, expected=0):
    ignored = {"platform", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignored}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    proc = subprocess.run(args, cwd=work, env=env, capture_output=True, timeout=180,
                          encoding="utf-8", errors="replace")
    for suffix, text in (("out", proc.stdout), ("err", proc.stderr)):
        (work / f"{name}.{suffix}").write_text(text, encoding="utf-8")
    if proc.returncode != expected:
        raise RuntimeError(f"{name} exited {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines(), proc.stderr.splitlines()


def row(name):
    return "\t".join(["InheritedFields", name, *(str(x ^ 15) for x in INPUTS)])


def compare(work, dll, host):
    print(dll, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    for tier in (0, 1):
        reference, _ = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, dll, tier=tier)
        if reference != [FX, *map(row, NAMES)]:
            raise ValueError(f"unexpected .NET output with tiering={tier}: {reference}")
    rows = work / "expected.tsv"
    rows.write_text("\n".join(reference[1:]) + "\n", encoding="utf-8", newline="\n")
    if host:
        actual, _ = run(work, "native", host, dll, rows)
        expected = [f"PASS InheritedFields::{name} 5" for name in NAMES]
        expected.append(f"NovaCLR priority methods={len(NAMES)} rows={5 * len(NAMES)} exceptions=0")
        if actual != expected:
            raise ValueError(f"unexpected field result {actual}")
        print(actual[-1], flush=True)


def reject(work, host, raw, case, entry, offset, field, diagnostic):
    # Only NovaCLR sees the invalid field operands. The result sentinel and
    # exact verifier reason must survive every invocation.
    folder = work / case
    folder.mkdir()
    image = bytearray(raw)
    image[offset:offset+4] = field
    dll = folder / "InheritedFields.dll"
    dll.write_bytes(image)
    rows = folder / "expected.tsv"
    rows.write_text(row(entry) + "\n", encoding="utf-8", newline="\n")
    actual, errors = run(folder, "native", host, dll, rows, expected=1)
    faults = [f"InheritedFields::{entry} input={x} expected={x ^ 15} actual=-2147483648 status=3"
              for x in INPUTS]
    if (actual != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or errors[::2] != faults or
            len(errors) != 2 * len(INPUTS) or any(diagnostic not in e for e in errors[1::2])):
        raise ValueError(f"unexpected {case} result {errors}")
    print(f"{case} rejected for five inputs (status 3)", flush=True)


def verify(work, host):
    run(work, "build", "dotnet", "build", HERE / "InheritedFields.csproj", "--nologo", "-m:1",
        "-c", "Release", "--artifacts-path", work)
    dll = work / "bin/InheritedFields/release/InheritedFields.dll"
    compare(work, dll, host)

    # Leave full I4 values on the stack for each narrow stfld. A field must
    # enforce its own signedness and width, even outside a C# cast sequence.
    raw = dll.read_bytes()
    stores = list(re.finditer(rb"([\x67\x68\xd1\xd2])\x7d(...\x04)", raw, re.DOTALL))
    if b"".join(m[1] for m in stores) != bytes.fromhex("67 d2 d1 d1 68 d2 68 67 d2 d1 d1 d2"):
        raise ValueError("unexpected narrow store sequence in Release IL")
    image = bytearray(raw)
    for match in stores:
        image[match.start(1)] = 0
    folder = work / "raw"
    folder.mkdir()
    for suffix in (".runtimeconfig.json", ".deps.json"):
        shutil.copyfile(dll.with_suffix(suffix), folder / dll.with_suffix(suffix).name)
    variant = folder / dll.name
    variant.write_bytes(image)
    compare(folder, variant, host)
    if not host:
        return

    # Match the only this.Copy = this.Seed assignment and prove that its
    # FieldDefs match the corresponding two short stores before mutation.
    copies = list(re.finditer(rb"\x02\x02\x7b(...\x04)\x7d(...\x04)", raw, re.DOTALL))
    if (len(copies) != 1 or copies[0][1] != stores[6][2] or copies[0][2] != stores[4][2] or
            stores[0][2] != stores[7][2] or stores[2][2] != stores[9][2]):
        raise ValueError("unexpected constructor or hidden field identities")
    assignment = copies[0]
    reject(work, host, raw, "outside", "ShortWrite", stores[4].start(2), assignment[1],
           "store to readonly field")
    reject(work, host, raw, "derived", "ConstructorChain", assignment.start(2), assignment[1],
           "store to readonly field")
    reject(work, host, raw, "receiver", "HiddenFields", stores[0].start(2), stores[2][2],
           "invalid field receiver")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path, help="path to priority_plain")
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="keep inputs and logs in a new directory")
    args = parser.parse_args()
    if args.output:
        path = args.output.resolve()
        path.mkdir(parents=True)
    else:
        path = Path(tempfile.mkdtemp(prefix="novaclr-inherited-fields-")).resolve()
    try:
        verify(path, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained inputs and results", path)
        raise
    if not args.output:
        shutil.rmtree(path)
