"""Prove direct ValueType and Enum constructor calls and reject unrelated callers."""
import argparse
import hashlib
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
CALLERS = ("ValueTypeBase", "EnumBase+Inside")
INPUTS = (0, 1, -1, -2147483648, 2147483647)
TOTAL = "NovaCLR priority methods=2 rows=10 exceptions=0"


def check_trace(work):
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    if len(sites) != 2:
        raise ValueError("missing or duplicate constructor site")
    expected = []
    for rid, (caller, il) in enumerate(zip(CALLERS, (15, 7), strict=True), 1):
        target = f"{caller}::Exercise\tIL_{il:04X}\t28\t0A00000{rid}\t{caller}::Exercise\t0600000{rid}"
        if sites[rid - 1] != target:
            raise ValueError("unexpected constructor site")
        sequence = [target]
        if rid == 1:
            # The two local FieldDef operations bracket the first base call.
            prefix = f"{caller}::Exercise\t"
            suffix = f"\t04000001\t{caller}::Exercise\t06000001"
            sequence = [prefix + "IL_0003\t7D" + suffix, target, prefix + "IL_001C\t7B" + suffix]
        expected.extend(sequence * len(INPUTS))
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if raw != expected:
        raise ValueError(f"unexpected base constructor trace: {raw[:12]}")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*(row for row in raw if row in sites), sep="\n", file=stream)
    print("BaseRefs raw=20 targets=10 declarations=2")


def check_access(work, traced, plain):
    work.mkdir()
    oracle = work.parent / "bin/Oracle/release/Oracle.dll"
    if run(work, "dotnet", "--fx-version", "10.0.14", oracle, "--deny") != ["10.0.14 2 rejected"]:
        raise ValueError("missing access exception on reference")
    errors = []
    for rid, (caller, offset) in enumerate((("Outside", 15), ("Inside", 7)), 1):
        for x in INPUTS:
            sentinel = 2147483647 if x == -2147483648 else -2147483648
            errors.append(f"{caller}::Exercise input={x} expected={x} actual={sentinel} status=3")
            errors.append(f"  invoke: 0x0600000{rid} IL_{offset:04X}: inaccessible value base receiver "
                          f"[BaseRefs.dll!{caller}.Exercise]")
    for name, host, extra in (("plain", plain, []), ("native", traced, ["raw.tsv"])):
        proc = subprocess.run([host, "BaseRefs.dll", "cases.tsv", *extra],
                              cwd=work, timeout=120, capture_output=True)
        (work / (name + ".log")).write_bytes(proc.stdout + proc.stderr)
        if (proc.returncode != 1 or proc.stdout.decode("ascii").splitlines() != [TOTAL] or
                proc.stderr.decode("ascii").splitlines() != errors):
            raise ValueError(f"unexpected access result: {proc.stderr[:350]}")
    if (work / "raw.tsv").read_bytes():
        raise ValueError("rejected caller reached a constructor")
    print("Unrelated callers rejected on both hosts: 10 rows each")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 2 accepted":
        raise ValueError(version)
    files = [work / name for name in ("BaseRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("BaseRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {owner}::Exercise 5" for owner in CALLERS] + [TOTAL]
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "BaseRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete constructor output from {host}")
    if before != [path.read_bytes() for path in files]:
        raise ValueError("reference inputs changed")
    print(expected[-1])
    check_trace(work)
    check_access(work / "denied", traced, plain)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="Fresh directory for reference and traces")
    args = parser.parse_args()
    native, plain = (host.resolve(strict=True) for host in (args.native, args.plain))
    if native.samefile(plain):
        parser.error("use separate traced and plain hosts")
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-binder-refs-") as directory:
            verify(Path(directory), native, plain)
