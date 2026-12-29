"""Confirm direct void* conversion references using null values only."""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]


def declarations():
    return {
        "NativeNull::SignedFrom": ("System.IntPtr", "op_Explicit", "0001180F01"),
        "NativeNull::SignedTo": ("System.IntPtr", "op_Explicit", "00010F0118"),
        "NativeNull::UnsignedFrom": ("System.UIntPtr", "op_Explicit", "0001190F01"),
        "NativeNull::UnsignedTo": ("System.UIntPtr", "op_Explicit", "00010F0119"),
    }


def check_trace(work):
    expected = declarations()
    sites, targets = {}, {}
    for row in (work / "sites.tsv").read_text(encoding="ascii").splitlines():
        caller, site, op, token, entry, method, owner, name, blob = row.split("\t")
        if (caller != entry or entry in sites or token in targets or op != "28" or site != "IL_0002" or
                expected.get(entry) != (owner, name, blob)):
            raise ValueError(f"unexpected null conversion: {row}")
        sites[entry] = "\t".join((caller, site, op, token, entry, method))
        targets[token] = expected[entry]
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if sites.keys() != expected.keys() or Counter(raw) != Counter({row: 5 for row in sites.values()}):
        raise ValueError("incomplete native null trace")
    with (work / "trace.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print("caller\tsite\topcode\ttoken\tentry\tmethod", file=stream)
        for row in sorted(set(raw)):
            print(row, file=stream)
    with (work / "declarations.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print("token\ttype\tname\tsignature", file=stream)
        for token, target in sorted(targets.items()):
            print(token, *target, sep="\t", file=stream)
    print(f"Verified {len(raw)} executions, {len(sites)} sites, {len(targets)} declarations")
    return sites


def check_rejected(work, native):
    names = [prefix + op for prefix in ("Signed", "Unsigned")
             for op in ("From", "To", "Ctor", "Instance", "Indirect")]
    # The consumer checks the error status and that its result sentinel was not modified.
    with (work / "rejected.tsv").open("w", encoding="ascii", newline="\n") as stream:
        for name in names:
            print("NativeNull", name, 0, 0, 0, 0, 0, sep="\t", file=stream)
    result = subprocess.run([native, "Rejected.dll", "rejected.tsv"], cwd=work,
                            capture_output=True, encoding="utf-8", timeout=120)
    errors = result.stderr.splitlines()
    if result.returncode != 1 or result.stdout.splitlines() != ["NovaCLR priority methods=10 rows=50 exceptions=0"]:
        raise ValueError(f"unexpected rejection result: {result.stdout} {result.stderr}")
    for name in names:
        rows = [line for line in errors if line.startswith(f"NativeNull::{name} input=")]
        indirect = name.endswith("Indirect")
        status = 3 if indirect else 5
        if len(rows) != 5 or any(not row.endswith(f" status={status}") for row in rows):
            raise ValueError(f"wrong failure for {name}: {rows}")
        offset = "0007" if indirect else "0005" if name.endswith("Instance") else "0002"
        reason = "operand type mismatch" if indirect else "non-null native pointer"
        detail = f"IL_{offset}: {reason} [Rejected.dll!NativeNull.{name}]"
        if sum(line.endswith(detail) for line in errors) != 5:
            raise ValueError(f"unexpected diagnostic for {name}: {result.stderr}")
    print("Rejected 40 non-null values and 10 indirect loads")


def verify(work, native, trace_host=None):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 4":
        raise ValueError(version)
    dll = work / "NativeNull.dll"
    inputs = dll.read_bytes(), (work / "cases.tsv").read_bytes()
    print("NativeNull.dll SHA256", hashlib.sha256(inputs[0]).hexdigest())
    if native:
        expected = [f"PASS {entry} 5" for entry in declarations()]
        expected.append("NovaCLR priority methods=4 rows=20 exceptions=0")
        if run(work, native, dll, "cases.tsv") != expected:
            raise ValueError("plain host mismatch")
        print(expected[-1])
        check_rejected(work, native)
        if trace_host:
            if run(work, trace_host, dll, "cases.tsv", "raw.tsv") != expected:
                raise ValueError("instrumented host mismatch")
            check_rejected(work, trace_host)
            if inputs != (dll.read_bytes(), (work / "cases.tsv").read_bytes()):
                raise ValueError("operator inputs changed")
            check_trace(work)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--trace-host", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.trace_host and not args.native:
        parser.error("--trace-host requires --native")
    plain = args.native.resolve(strict=True) if args.native else None
    traced = args.trace_host.resolve(strict=True) if args.trace_host else None
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
        verify(folder, plain, traced)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-native-null-") as folder:
            verify(Path(folder), plain, traced)
