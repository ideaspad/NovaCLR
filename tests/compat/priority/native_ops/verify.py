"""Exercise actual IntPtr and UIntPtr operator MemberRefs independently of Priority.dll."""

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
    # Each signature is the unnormalized MemberRef blob. In particular the
    # offset operand stays Int32 for both signed and unsigned native values.
    result = {}
    for prefix, native, narrow, wide in (("", "18", "08", "0A"), ("U", "19", "09", "0B")):
        owner = "System." + prefix + "IntPtr"
        for op in ("Addition", "Subtraction", "Equality", "Inequality"):
            shape = native + native + "08" if op in ("Addition", "Subtraction") else "02" + native + native
            result[prefix + op] = (owner, "op_" + op, "0002" + shape)
        for size, tag in (("32", narrow), ("64", wide)):
            result[prefix + "From" + size] = (owner, "op_Explicit", "0001" + native + tag)
            result[prefix + "To" + size] = (owner, "op_Explicit", "0001" + tag + native)
        result[prefix + "NarrowOverflow"] = result[prefix + "To32"]
    return {"NativeOps::" + entry: key for entry, key in result.items()}


def check_trace(work):
    expected = declarations()
    methods, tokens = set(), {}
    sites = {}
    for row in (work / "sites.tsv").read_text(encoding="ascii").splitlines():
        caller, site, op, token, entry, method, owner, name, blob = row.split("\t")
        declaration = (owner, name, blob)
        if (caller != entry or entry in sites or method in methods or op != "28" or
                expected.get(entry) != declaration or tokens.setdefault(token, declaration) != declaration):
            raise ValueError(f"unexpected operator reference: {row}")
        sites[entry] = "\t".join((caller, site, op, token, entry, method))
        methods.add(method)
    if sites.keys() != expected.keys() or len(tokens) != 16 or set(tokens.values()) != set(expected.values()):
        raise ValueError("incomplete operator declarations")
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if Counter(raw) != Counter({row: 5 for row in sites.values()}):
        raise ValueError("operator execution trace does not match the DLL")
    with (work / "trace.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print("caller\tsite\topcode\ttoken\tentry\tmethod", file=stream)
        for row in sorted(set(raw)):
            print(row, file=stream)
    with (work / "declarations.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print("token\ttype\tname\tsignature", file=stream)
        for token, declaration in sorted(tokens.items()):
            print(token, *declaration, sep="\t", file=stream)
    print(f"Verified {len(raw)} executions, {len(sites)} sites, {len(tokens)} declarations")
    return sites


def check_rejected(work, native, traced, sites, rows):
    # The scalar planner now decodes conv.i, so both planners reach the
    # same bad call in Addition. A tie preserves the scalar diagnostic.
    # The exception regions on both narrowing wrappers still require the
    # typed planner, which must identify the exact offending MemberRef.
    for name, reason in (("Addition", "unsupported MemberRef call"),
                         ("UFrom32", "unsupported MemberRef call"),
                         ("NarrowOverflow", "unbound external method"),
                         ("UNarrowOverflow", "unbound external method")):
        entry = "NativeOps::" + name
        fields = sites[entry].split("\t")
        offset, method = fields[1], fields[5]
        case, = (row for row in rows if row.startswith("NativeOps\t" + name + "\t"))
        case_file = work / f"bad-{name}.tsv"
        case_file.write_text(case + "\n", encoding="ascii")
        raw = work / f"bad-{name}-raw.tsv"
        for host, extra in ((native, []), (traced, [raw])):
            result = subprocess.run([host.resolve(strict=True), f"bad-{name}.dll", case_file, *extra],
                                    cwd=work, capture_output=True, timeout=120, encoding="utf-8")
            failed = [s for s in result.stderr.splitlines() if s.startswith(entry + " input=")]
            if (result.returncode != 1 or result.stdout.splitlines() !=
                    ["NovaCLR priority methods=1 rows=5 exceptions=0"] or
                    len(failed) != 5 or any(not s.endswith(" status=5") for s in failed) or
                    result.stderr.count(f"0x{method} {offset}: {reason}") != 5):
                raise ValueError(f"{name} signature was not rejected by {host}: {result.stderr}")
        if raw.read_bytes():
            raise ValueError(f"{entry} ran despite invalid operator signature")
    print("Both hosts rejected 20 invalid calls before execution")


def verify(work, native, trace_host=None):
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("Requires .NET SDK 10")
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    line, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if line != "10.0.14 18":
        raise ValueError(line)
    dll = work / "NativeOps.dll"
    original = dll.read_bytes(), (work / "cases.tsv").read_bytes()
    rows = (work / "cases.tsv").read_text(encoding="utf-8").splitlines()
    entries = [row.split("\t")[1] for row in rows]
    if len(rows) != 18 or {"NativeOps::" + entry for entry in entries} != declarations().keys():
        raise ValueError("incomplete native operator reference")
    print("Microsoft .NET", line, "SDK", sdk, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest())
    if native:
        lines = run(work, native.resolve(strict=True), dll, "cases.tsv")
        expected = [f"PASS NativeOps::{name} 5" for name in entries]
        expected.append("NovaCLR priority methods=18 rows=90 exceptions=0")
        if lines != expected:
            raise ValueError(lines)
        print(lines[-1])
        if trace_host:
            instrumented = run(work, trace_host.resolve(strict=True), dll, "cases.tsv", "raw.tsv")
            if instrumented != expected or original != (dll.read_bytes(), (work / "cases.tsv").read_bytes()):
                raise ValueError("trace host output or inputs differ")
            sites = check_trace(work)
            check_rejected(work, native, trace_host, sites, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--native", type=Path)
    target.add_argument("--reference-only", action="store_true")
    parser.add_argument("--trace-host", type=Path, help="Instrumented compat_priority in addition to --native")
    parser.add_argument("--output", type=Path, help="New directory for inputs, reference, and traces")
    options = parser.parse_args()
    if options.trace_host and not options.native:
        parser.error("--trace-host requires --native")
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
        verify(folder, options.native, options.trace_host)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-native-ops-") as folder:
            verify(Path(folder), options.native, options.trace_host)
