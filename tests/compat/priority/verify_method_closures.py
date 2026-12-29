"""Compare construction and identity of generic methods across three NovaCLR hosts."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import tempfile

from verify import HERE, image_digest, run

METHODS = ("Definition", "GenericFlags", "OrdinaryFlags", "OrdinaryDefinition", "FormalRoundTrip",
           "NullArgument", "ClosedArguments", "Repeated", "Rehash", "FreshArrays", "VoidArg",
           "Excess", "Missing", "Empty", "Many", "DistinctDefinitions")


def reference(work):
    root = work / "priority"
    (root / "oracle").mkdir(parents=True)
    for source in ("Priority.csproj", "oracle/Oracle.csproj", "oracle/Program.cs"):
        shutil.copyfile(HERE / source, root / source)
    shutil.copyfile(HERE / "method_origins/generic_method_closure.cs.in", root / "GenericMethodCases.cs")
    run(work, "dotnet", "build", root / "oracle/Oracle.csproj", "--artifacts-path", work / "artifacts",
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "artifacts/bin/Oracle/release"
    result = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    cases = work / "cases.tsv"
    rows = [r.split("\t") for r in cases.read_text(encoding="utf-8-sig").splitlines()]
    if result != [f"10.0.14 {len(METHODS)}"] or len(rows) != len(METHODS):
        raise ValueError("incomplete reference")
    if sorted((owner, name) for owner, name, *_ in rows) != [("GenericMethodCases", m) for m in sorted(METHODS)]:
        raise ValueError("changed closure entry set")
    if any(len(row) != 7 or any(not -(2**31) <= int(v) < 2**31 for v in row[2:]) for row in rows):
        raise ValueError("invalid closure result")
    return output / "Priority.dll", cases, rows



# Counts apply to the source-level API calls, including calls that throw.
# InternalCall/QCall services beneath these frames are separate events.
def audit(path, core):
    prefix = "System.Reflection.RuntimeMethodInfo::"
    expected = {
        prefix + "MakeGenericMethod": ("0600874E", 120, 35),
        prefix + "GetGenericArguments": ("06008750", 80, 0),
        prefix + "GetGenericMethodDefinition": ("06008751", 40, 5),
        "System.RuntimeType::SanityCheckGenericArguments": ("060008E2", 110, 25),
    }
    calls = Counter()
    making = Counter()
    active = []
    with path.open(encoding="utf-8") as trace:
        for row in trace:
            fields = row.rstrip("\n").split("\t")
            entry, _, _, _, _, image, token, target, phase = fields
            if target not in expected:
                continue
            if image != core or expected[target][0] != token or phase not in ("enter", "return", "throw", "unwind"):
                raise ValueError(row)
            if phase == "enter":
                active.append(fields[:-1])
                if target == prefix + "MakeGenericMethod":
                    making[entry] += 1
            elif phase == "throw":
                # A throw records the location inside the callee.
                if (not active or entry != active[-1][0] or fields[5:8] != active[-1][5:8]
                        or fields[1:3] != [image, token] or fields[4] != "00000000"):
                    raise ValueError("wrong location for generic method exception")
            elif not active or active.pop() != fields[:-1]:
                raise ValueError("unmatched generic method frame")
            calls[target, phase] += 1
    for target, (_, entries, faults) in expected.items():
        if (calls[target, "enter"], calls[target, "unwind"], calls[target, "return"]) != (
                entries, faults, entries - faults):
            raise ValueError((target, calls))
    if (calls[prefix + "GetGenericMethodDefinition", "throw"] != 5 or
            calls["System.RuntimeType::SanityCheckGenericArguments", "throw"] != 20):
        raise ValueError("incorrect generic exception origin")
    if active or making["GenericMethodCases::Rehash"] != 35 or making["GenericMethodCases::NullArgument"] != 10:
        raise ValueError(("closure cache or null argument calls", making))
    print("PASS 120 MakeGenericMethod entries, 35 unwinds, 80 argument reads, 40 definition reads")


def check(args, work):
    dll, cases, rows = reference(work)
    fx = args.runtime.resolve(strict=True)
    images = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    expected = [f"PASS {owner}::{method} 5" for owner, method, *_ in rows]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * 5} exceptions=0")
    hosts = args.hosts.resolve(strict=True)
    files = [dll, cases, *images]
    hashes = {p: image_digest(p) for p in files}
    for host in ("priority_plain", "compat_priority", "bcl_audit_host"):
        extra = []
        if host == "compat_priority":
            images.reverse()
        if host == "bcl_audit_host":
            extra = ["dispatch.tsv", "managed.tsv"]
        load = [item for path in images for item in ("--load", path)]
        log = run(work, hosts / (host + ".exe"), *load, dll, cases, *extra)
        (work / (host + ".log")).write_text("\n".join(log) + "\n", encoding="utf-8")
        if log != expected:
            raise ValueError(f"incomplete replay by {host}")
    if any(image_digest(p) != h for p, h in hashes.items()):
        raise ValueError("closure image drift")
    audit(work / "managed.tsv", hashes[fx / "System.Private.CoreLib.dll"])
    print("PASS three hosts, 16 generic method entries and 80 inputs per host")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True)
        check(args, args.out.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-closure-") as temp:
            check(args, Path(temp))


if __name__ == "__main__":
    main()
