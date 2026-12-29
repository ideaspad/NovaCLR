"""Compare weak field lifetimes with .NET 10, including actual managed finalizer dispatch."""

import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
MASKS = {
    "TemporaryWrappers": 0,
    "Resurrection": 2003, "StrongAlias": 2175, "StaticAliases": 15, "InstanceAliases": 7,
    "BoxedOwnerRoot": 1, "BoxedWrappers": 7, "ArrayWrappers": 3, "NullWrapper": 7,
    "Requeue": 15, "OldOwner": 3, "Publish": 0, "Resume": 15, "AcrossEntries": 3,
}


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    result = subprocess.run(args, cwd=work, env=env, timeout=300, capture_output=True)
    output = result.stdout.decode("utf-8").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    if result.returncode != code:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" + "\n".join(output + errors))
    return output, errors


def prepare(work):
    for name in ("WeakFields.cs", "WeakFields.csproj", "Program.cs"):
        shutil.copyfile(Path(__file__).with_name(name), work / name)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    version, _ = run(work, "dotnet", "--version")
    if not version or version[-1] != "10.0.403":
        raise ValueError(f"Unexpected SDK version {version}")
    run(work, "dotnet", "build", "WeakFields.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:NuGetAudit=false", "-p:UseSharedCompilation=false")
    dll = work / "bin/Release/net10.0/WeakFields.dll"
    rows, _ = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    expected = []
    for name, mask in MASKS.items():
        values = [x ^ (0 if name == "AcrossEntries" and not x else mask) for x in INPUTS]
        expected.append(f"WeakFieldCases\t{name}\t" + "\t".join(map(str, values)))
    if rows != expected:
        raise ValueError(f"Unexpected .NET observations or invocation order {rows}")
    print("WeakFields.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll, cases


def reject(work, host, dll, audit):
    reasons = {"ThreadSlot": "unsupported thread static reference",
               "FieldBorrow": "unsupported weak reference field"}
    cases = work / "reject.tsv"
    cases.write_text("".join(f"UnsupportedWeakFields\t{name}" + "\t0" * 5 + "\n" for name in reasons),
                     encoding="ascii")
    trace = work / "reject_dispatch.tsv"
    output, errors = run(work, host, dll, cases, *([trace] if audit else []), code=1)
    if output != ["NovaCLR priority methods=2 rows=10 exceptions=0"] or len(errors) != 20:
        raise ValueError(f"Unexpected rejection output {output} {errors}")
    for name, reason in reasons.items():
        for value in INPUTS:
            diagnostic = (f"UnsupportedWeakFields::{name} input={value} expected=0 "
                          "actual=-2147483648 status=5")
            if errors.count(diagnostic) != 1:
                raise ValueError(f"Expected clean rejection {diagnostic} in {errors}")
        if sum(reason in line and f"!UnsupportedWeakFields.{name}]" in line for line in errors) != 5:
            raise ValueError(f"Missing diagnostic {name} {errors}")
    if audit and trace.stat().st_size:
        raise ValueError("Rejected method executed before validation")


def audit_trace(trace):
    observed = set()
    writes = Counter()
    temporaries = 0
    for row in trace.read_text(encoding="utf-8").splitlines():
        caller, site, opcode, token, entry, _ = row.split("\t")
        observed.add(entry)
        if caller == "WeakFieldCases::TemporaryWrappers" and opcode == "73":
            temporaries += 1
        if caller in ("Reborn::Finalize", "Renewed::Finalize") and opcode == "80":
            writes[(entry, caller, site, token)] += 1
    if temporaries != 5 * 15000:
        raise ValueError(f"Missing temporary wrappers {temporaries}")
    if observed != {f"WeakFieldCases::{name}" for name in MASKS}:
        raise ValueError(f"Missing execution trace {observed}")
    expected = {
        ("WeakFieldCases::Resurrection", "Reborn::Finalize"): [5] * 4,
        ("WeakFieldCases::StrongAlias", "Reborn::Finalize"): [5] * 6,
        ("WeakFieldCases::Requeue", "Renewed::Finalize"): [5, 10],
    }
    actual = {}
    for (entry, caller, _, _), count in writes.items():
        actual.setdefault((entry, caller), []).append(count)
    if {key: sorted(value) for key, value in actual.items()} != expected:
        raise ValueError(f"Unexpected managed finalizer writes {writes}")


def verify(work, plain, audit, storage):
    if plain.samefile(audit):
        raise ValueError("supply separate ordinary and trace hosts")
    dll, cases = prepare(work)
    expected = [f"PASS WeakFieldCases::{name} 5" for name in MASKS]
    expected.append(f"NovaCLR priority methods={len(MASKS)} rows={len(MASKS) * 5} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, traced in ((plain, False), (audit, True)):
        output, errors = run(work, host, dll, cases, *([trace] if traced else []))
        if output != expected or errors:
            raise ValueError(f"Unexpected output from {host} {output} {errors}")
        reject(work, host, dll, traced)
    audit_trace(trace)
    if storage:
        output, errors = run(work, storage.resolve(strict=True), dll)
        if output != ["Weak field clone, reclamation, invalid ownership and exact binding passed"] or errors:
            raise ValueError(f"Field storage check failed {output} {errors}")
        print(output[0])
    print(*expected, sep="\n")
    print("Each host matched 70 observations and preserved all 10 rejection sentinels")
    print("Verified 20 managed finalizer executions in the audit trace")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--storage", type=Path, help="matching weak_field_store_test executable")
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-weak-fields-")).resolve()
    try:
        verify(directory, options.plain.resolve(strict=True), options.native.resolve(strict=True), options.storage)
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
