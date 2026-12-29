"""Verify name binding to the already executing unsigned entry assembly."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from stream_contexts.verify import INPUTS, build, run

NAME = "EntryIdentity"
VERSION = "2.10.20.30"
FOUND = 1 | 2 | 4 | 32 | 64
MISSING = 8 | 32 | 64


def full(version=VERSION, name=NAME, culture="neutral", token="null"):
    return f"{name}, Version={version}, Culture={culture}, PublicKeyToken={token}"


def cases():
    # Expected selections are fixed independently of the NovaCLR loader.
    requests = (
        ("Simple", NAME, FOUND),
        ("Lower", NAME.lower(), FOUND),
        ("Upper", NAME.upper(), FOUND),
        ("Exact", full(), FOUND),
        ("LowerFull", full(name=NAME.lower()), FOUND),
        ("UpperFull", full(name=NAME.upper()), FOUND),
        ("TwoParts", NAME + ", Version=2.10", FOUND),
        ("ThreeParts", NAME + ", Version=2.10.20", FOUND),
        ("VersionOnly", NAME + ", Version=" + VERSION, FOUND),
        ("LowerMajor", full("1.65534.65534.65534"), FOUND),
        ("LowerMinor", full("2.9.65534.65534"), FOUND),
        ("LowerBuild", full("2.10.19.65534"), FOUND),
        ("LowerRevision", full("2.10.20.29", NAME.lower()), FOUND),
        ("HigherRevision", full("2.10.20.31", NAME.lower()), MISSING),
        ("HigherBuild", full("2.10.21.0"), MISSING),
        ("HigherMinor", full("2.11.0.0"), MISSING),
        ("HigherMajor", full("3.0.0.0"), MISSING),
        ("Culture", full(culture="fr-FR"), MISSING),
        ("Token", full(token="0011223344556677"), FOUND),
        ("Missing", NAME + ".Absent", MISSING),
        ("AbsentFull", full(name=NAME + ".Absent"), MISSING),
    )
    for route in ("ByText", "ByName", "ByContext"):
        for label, request, mask in requests:
            yield route + label, route, request, mask


def verify(work, host):
    entries = list(cases())
    methods = [f'public static int {key}(int x) => Lookup(x, {route}, "{request}");'
               for key, route, request, _ in entries]
    calls = [f"Write(nameof({key}), {key});" for key, *_ in entries]
    source = (HERE / "Entry.cs").read_text(encoding="utf-8")
    source = source.replace("/*METHODS*/", "\n    ".join(methods)).replace("/*CALLS*/", "\n        ".join(calls))
    dll = build(work / "caller", NAME, source, version=VERSION)
    original = hashlib.sha256(dll.read_bytes()).digest()
    version, *rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    table = work / "cases.tsv"
    table.write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    expected = ["\t".join(("Entry", key, *(str(x ^ mask) for x in INPUTS))) for key, _, _, mask in entries]
    if version != "10.0.14" or len(rows) != len(expected):
        raise ValueError(f"unexpected .NET reference {version} rows={len(rows)}")
    for row, wanted in zip(rows, expected, strict=True):
        if row != wanted:
            raise ValueError(f"unexpected .NET result {row!r}, expected {wanted!r}")
    count = len(entries) * len(INPUTS)
    print(f"Microsoft .NET {version} entry lookups={count}", flush=True)
    if not host:
        return
    result = subprocess.run([host, dll, table], cwd=work, capture_output=True, timeout=150)
    (work / "native.out").write_bytes(result.stdout)
    (work / "native.err").write_bytes(result.stderr)
    if hashlib.sha256(dll.read_bytes()).digest() != original:
        raise ValueError("entry image changed during verification")
    passed = [f"PASS Entry::{key} {len(INPUTS)}" for key, *_ in entries]
    passed.append(f"NovaCLR priority methods={len(entries)} rows={count} exceptions=0")
    if result.returncode or result.stdout.decode("utf-8").splitlines() != passed or result.stderr:
        raise ValueError(f"NovaCLR failed with {result.returncode}, inspect native.out and native.err")
    print(f"NovaCLR entry lookups={count}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="nclr-entry-"))
    try:
        verify(directory, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained entry inputs", directory)
        raise
    if not args.output:
        shutil.rmtree(directory)
