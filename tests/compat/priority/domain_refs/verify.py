"""Check virtual Object slots and exact AppDomain/AssemblyLoadContext override references."""
import argparse
import hashlib
from pathlib import Path
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
DLL = "DomainRefs.dll"
NAMES = ("Domain", "Context", "DomainSlot", "ContextSlot")
INPUTS = (0, 1, -1, -2147483648, 2147483647)
SUMMARY = "NovaCLR priority methods=2 rows=10 exceptions=0"


def trace_row(index, offset, opcode, rid):
    entry = f"DomainRefs::{NAMES[index]}"
    return f"{entry}\tIL_{offset:04X}\t{opcode}\t{0x0A000000 + rid:08X}\t{entry}\t{0x06000001 + index:08X}"


def check_calls(work, native, plain, *, controls):
    indices = (2, 3) if controls else (0, 1)
    cases = "slots.tsv" if controls else "cases.tsv"
    raw = "controls-raw.tsv" if controls else "raw.tsv"
    expected = [f"PASS DomainRefs::{NAMES[i]} 5" for i in indices] + [SUMMARY]
    for host, args in ((plain, []), (native, [raw])):
        if run(work, host, DLL, cases, *args) != expected:
            raise ValueError(f"incorrect {cases} results from {host}")
    trace = (work / raw).read_text(encoding="ascii").splitlines()
    rows = []
    for index in indices:
        rows.extend([trace_row(index, 0, "28", 4 + index % 2),
                     trace_row(index, 5, "6F", 3 if controls else index + 1),
                     trace_row(index, 16, "6F", 6)] * len(INPUTS))
    if trace != rows:
        raise ValueError(f"{raw} differs from emitted IL")
    if not controls:
        with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
            print(*trace[1::3], sep="\n", file=stream)
    print(f"{cases}: both hosts passed 10 rows, 30 trace records")


def verify(work, native, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "--nologo", "-m:1", "-c", "Release", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 4":
        raise ValueError(f"unexpected reference: {version}")
    files = [work / name for name in (DLL, "cases.tsv", "slots.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print(DLL, "SHA256", hashlib.sha256(before[0]).hexdigest())
    sites = [trace_row(i, 5, "6F", rid) for i, rid in enumerate((1, 2, 3, 3))]
    if before[3].decode("ascii").splitlines() != sites:
        raise ValueError("wrong override or control declaration")
    values = "\t".join(str(x ^ 1) for x in INPUTS)
    rows = [f"DomainRefs\t{name}\t{values}" for name in NAMES]
    if before[1].decode("ascii").splitlines() != rows[:2] or before[2].decode("ascii").splitlines() != rows[2:]:
        raise ValueError("unexpected .NET 10 results")
    print(".NET 10.0.14 executed 2 exact overrides and 2 controls, 20 rows")
    check_calls(work, native, plain, controls=True)
    check_calls(work, native, plain, controls=False)
    if before != [path.read_bytes() for path in files]:
        raise ValueError("reference inputs changed during verification")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True, help="Instrumented priority host")
    parser.add_argument("--plain", type=Path, required=True, help="Plain priority host")
    parser.add_argument("--output", type=Path, help="Fresh directory for the fixture, traces and original errors")
    options = parser.parse_args()
    traced, untraced = (path.resolve(strict=True) for path in (options.native, options.plain))
    if traced.samefile(untraced):
        parser.error("use separate traced and plain hosts")
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
        verify(folder, traced, untraced)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-domain-refs-") as temp:
            verify(Path(temp), traced, untraced)
