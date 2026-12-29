"""Compare C# 14 combinations, including the dependency contract for migrated Rune calls."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from verify import run

METHODS = ("ArraySpanExtension", "ByteOrder", "ConditionalIndex", "ConditionalProperty",
           "ConditionalThrow", "DelegateProperty", "ReturnedCopy", "ReturnedRest",
           "ScalarProperty", "TupleAndRange")
SCALAR = "MixedCases::ScalarProperty"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
RUNE_CALLS = (("System.Text.Rune::.ctor", "06004ABC"),
              ("System.Text.Rune::GetRuneAt", "06004ADB"),
              ("System.Text.Rune::get_Value", "06004ACF"))


def expected(methods):
    return [f"PASS MixedCases::{name} 5" for name in methods] + [
        f"NovaCLR priority methods={len(methods)} rows={len(methods) * 5} exceptions=0"]


def split_rows(folder, cases):
    rows = cases.splitlines(keepends=True)
    scalar, = (row for row in rows if row.startswith(b"MixedCases\tScalarProperty\t"))
    (folder / "scalar.tsv").write_bytes(scalar)
    (folder / "standalone.tsv").write_bytes(b"".join(row for row in rows if row != scalar))
    return scalar.decode("utf-8").split()[2:]


def reject(folder, host, dll, values, args, reason, logs):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    proc = subprocess.run([host, *args, dll, "scalar.tsv", *logs], cwd=folder, env=env,
                          capture_output=True, timeout=600)
    errors = proc.stderr.decode("utf-8").splitlines()
    if (proc.returncode != 1 or proc.stdout.decode("utf-8").splitlines() != expected(("ScalarProperty",))[-1:]
            or len(values) != 5 or len(errors) != 10 or any((folder / f).read_bytes() for f in logs)):
        raise ValueError(f"unexpected rejection by {host} {args}: {proc}")
    for i, x in enumerate(INPUTS):
        result = f"{SCALAR} input={x} expected={values[i]} actual=-2147483648 status=5"
        detail = (r"  invoke: 0x06[0-9A-F]{6} IL_[0-9A-F]{4}: " + reason
                  + r" \[Combinations\.dll!MixedCases\.ScalarProperty\]")
        if errors[2*i] != result or not re.fullmatch(detail, errors[2*i+1]):
            raise ValueError(f"wrong failure for {host} {args}: {errors[2*i:2*i+2]}")


def check_audit(folder, dll, core):
    raw = [line.split("\t") for line in (folder / "calls.tsv").read_text().splitlines()]
    events = [line.split("\t") for line in (folder / "managed.tsv").read_text().splitlines()]
    source = hashlib.sha256(dll.read_bytes()).hexdigest()
    target = hashlib.sha256(core.read_bytes()).hexdigest()
    wanted = []
    for i, (name, il, op, token, entry, caller) in enumerate(raw):
        if entry != SCALAR or op != "20000" or not name.startswith("System.Text.Rune::"):
            continue
        if not i or raw[i-1] != [SCALAR, il, "28", raw[i-1][3], SCALAR, caller]:
            raise ValueError(f"unpaired original call at {il}")
        operand = raw[i-1][3]
        if not operand.startswith("0A"):
            raise ValueError(f"unexpected Rune operand {operand}")
        for action in ("enter", "return"):
            wanted.append([SCALAR, source, caller, il, operand, target, token, name, action])
    observed = [row for row in events if row[0] == SCALAR and row[1] == source
                and row[7].startswith("System.Text.Rune::")]
    calls = [(row[7], row[6]) for row in wanted[::2]]
    if calls != list(RUNE_CALLS) * len(INPUTS) or observed != wanted:
        raise ValueError(f"incorrect original Rune calls: {calls}")


def check_host(folder, host, dll, runtime, core, values, audit=False):
    logs = ["calls.tsv", "managed.tsv"] if audit else []
    loaded = ["--load", runtime, "--load", core]
    if run(folder, host, *loaded, dll, "mixed.tsv", *logs) != expected(METHODS):
        raise ValueError(f"incomplete output from {host} with Runtime and CoreLib")
    if audit:
        check_audit(folder, dll, core)
    standalone = tuple(m for m in METHODS if m != "ScalarProperty")
    if run(folder, host, dll, "standalone.tsv") != expected(standalone):
        raise ValueError(f"incomplete standalone output from {host}")
    for name, args, reason in (("bare", [], "unbound external method"),
                               ("core", ["--load", core], "unbound external method"),
                               ("facade", ["--load", runtime], "assembly: missing identity")):
        reject(folder, host, dll, values, args, reason, [name + "-" + log for log in logs])


def verify(work, hosts, audit=None):
    rows = None
    framework = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App/10.0.14"
    runtime = (framework / "System.Runtime.dll").resolve(strict=True)
    core = (framework / "System.Private.CoreLib.dll").resolve(strict=True)
    for mode in ("Release", "Debug"):
        folder = work / mode
        folder.mkdir()
        run(folder, "dotnet", "build", HERE / "Combinations.csproj", "--artifacts-path", folder,
            "-c", mode, "--nologo", "-m:1", "-p:NuGetAudit=false")
        dll = folder / "bin/Combinations" / mode.lower() / "Combinations.dll"
        if run(folder, "dotnet", "--fx-version", "10.0.14", dll) != ["10.0.14"]:
            raise ValueError("unexpected runtime")
        cases = (folder / "mixed.tsv").read_bytes()
        if rows is not None and cases != rows:
            raise ValueError("reference results differ by configuration")
        rows = cases
        values = split_rows(folder, cases)
        for host in hosts:
            check_host(folder, host, dll, runtime, core, values)
        if audit:
            check_host(folder, audit, dll, runtime, core, values, audit=True)
        print(mode, expected(METHODS)[-1], "standalone=45 rejected=3x5")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, help="add bcl_audit_host original IL checks")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    hosts = options.native.resolve(strict=True), options.plain.resolve(strict=True)
    audit = options.audit.resolve(strict=True) if options.audit else None
    if options.output:
        options.output.mkdir(parents=True)
        verify(options.output.resolve(), hosts, audit)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-mixed-") as folder:
            verify(Path(folder), hosts, audit)
