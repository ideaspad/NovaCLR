"""Compare isolated NovaCLR binding to .NET 10.0.14 win-x64 without invoking any probe.

python -B tests/compat/exitcode_binding/verify.py --host HOST --out NEW
Exit 0 requires the pinned DLLs, eight matching sites, and all native refusal controls.
"""
import argparse
import csv
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
EVIDENCE = HERE.parents[2] / "docs/evidence/bcl-signed"
sys.path.insert(0, str(HERE.parent / "bcl_audit"))
from icall_cases import PROBES, PROJECT_EXE, TEMPLATE, build, digest, require


def dotnet_runtime():
    output = subprocess.check_output(["dotnet", "--list-runtimes"], timeout=60, text=True)
    prefix = "Microsoft.NETCore.App 10.0.14 ["
    roots = [Path(line[len(prefix):-1]) for line in output.splitlines()
             if line.startswith(prefix) and line.endswith("]")]
    require(len(roots) == 1, "need one .NET 10.0.14 runtime")
    return roots[0] / "10.0.14"


def build_caller(out, variant):
    # Reuse the exact archived source without calling icall_cases.prepare, which runs Main.
    wrappers, probes, requests = [], [], []
    for _, names, il, body in (reversed(PROBES) if variant else PROBES):
        name = names[variant]
        wrappers.append(f"public static int {name}(int x) {body}")
        probes.append(f"(Entry.{name}, [0, {il}]),")
        requests.append(f"{variant},{name},{il}")
    code = TEMPLATE.read_text(encoding="utf-8-sig").replace("// WRAPPERS", "\n    ".join(wrappers))
    code = code.replace("// PROBES", "\n            ".join(probes))
    folder = out / ("original", "renamed")[variant] / "caller"
    dll = build(folder, ("ReadOnlyCalls", "OtherQueries")[variant], code, PROJECT_EXE)
    return dll, requests


def run(command, out, label):
    with (out / (label + ".tsv")).open("wb") as output, (out / (label + ".log")).open("wb") as log:
        result = subprocess.run(command, cwd=out, timeout=240, stdout=output, stderr=log)
    errors = (out / (label + ".log")).read_text(encoding="utf-8", errors="replace")
    require(result.returncode == 0, f"{label} failed with status {result.returncode}\n{errors}")
    if errors:
        print(errors.rstrip())
    return [line.split("\t") for line in (out / (label + ".tsv")).read_text(encoding="utf-8").splitlines()]


def check_sites(rows, hashes):
    require(len(rows) == 13, "expected five images and eight sites")
    for row, value in zip(rows[:5], hashes, strict=True):
        require(len(row) == 4 and row[0] == "image" and row[-1].lower() == value, "image hash mismatch")
    with (EVIDENCE / "icall-first-errors.tsv").open(encoding="utf-8", newline="") as stream:
        records = {r["caller"]: r for r in csv.DictReader(stream, delimiter="\t")}
    for row in rows[5:]:
        require(len(row) == 22 and row[0] == "site" and row[2] in records, "unexpected or duplicate site")
        expected = records.pop(row[2])
        fields = ("caller_token", "il", "memberref", "method", "signature", "target", "signature")
        require([row[i] for i in (3, 5, 6, 11, 12, 17, 18)] == [expected[k] for k in fields],
                "unexpected reference or definition for " + row[2])
        require(row[21] == rows[4][2] and row[20] == "1000", "wrong target module or implementation")
    require(not records, "missing caller")


def check_controls(log, sites):
    """Check refusal status and recovery coverage independently of the native exit code."""
    rejects = {
        "missing CoreLib": 4,
        "foreign handle in first context": 2,
        "foreign handle in second context": 2,
        "invalid MemberRef " + sites[0][17]: 2,
        "invalid MemberRef 0A000000": 2,
        "invalid MemberRef 0AFFFFFF": 2,
        "stale handle": 2,
        "unresolved forwarder target": 4,
        "platform-only reference": 5,
        "old generation after reload": 2,
        "old forwarder generation": 2,
        "old platform generation": 2,
        "foreign handle with identical images": 2,
    }
    expected = [f"reject\t{name}\t{status}" for name, status in rejects.items()]
    for stage, group in (("original after rejection", sites[:4]),
                         ("surviving context", sites[4:]),
                         ("reloaded context", sites[4:])):
        expected.extend("\t".join(("recheck", stage, row[6], row[17], row[18])) for row in group)
    observed = [line for line in log.splitlines() if line.startswith(("reject\t", "recheck\t"))]
    require(sorted(observed) == sorted(expected),
            f"unexpected binding controls\n  missing {set(expected) - set(observed)}"
            f"\n  extra {set(observed) - set(expected)}\n  observations {len(observed)}")


def oracle(out):
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    callers, requests = zip(*(build_caller(out, variant) for variant in (0, 1)), strict=True)
    runtime = dotnet_runtime()
    libs = [runtime / name for name in (
        "System.Runtime.dll", "System.Runtime.InteropServices.dll", "System.Private.CoreLib.dll")]
    inputs = [*callers, *libs]
    pinned = {key: value for value, key in (row.split("  ") for row in
              (EVIDENCE / "icall-inputs.sha256").read_text(encoding="ascii").splitlines())}
    hashes = {}
    for path in inputs:
        key = path.relative_to(out).as_posix() if path.is_relative_to(out) else path.name
        hashes[path] = digest(path)
        require(hashes[path] == pinned[key], "different input bytes for " + key)
    project = out / "oracle"
    project.mkdir()
    shutil.copyfile(HERE.parent / "assemblies/Oracle.csproj", project / "Oracle.csproj")
    shutil.copyfile(HERE / "Oracle.cs", project / "Oracle.cs")
    subprocess.run(["dotnet", "build", "-c", "Release", "-p:NuGetAudit=false", "--nologo"],
                   cwd=project, timeout=180, check=True)
    probe = project / "bin/Release/net10.0/Oracle.dll"
    args = [*inputs, out / "platform.txt", *requests[0], *requests[1]]
    expected = run(["dotnet", "exec", "--fx-version", "10.0.14", probe, *args], out, "oracle")
    check_sites(expected, hashes.values())
    return args, hashes, expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    opt = parser.parse_args()
    if opt.out:
        out = opt.out.resolve()
        out.mkdir(parents=True)
    else:
        out = Path(tempfile.mkdtemp(prefix="exitcode-", dir=Path.cwd()))
    print("Read-only binding output:", out, flush=True)
    os.environ.pop("LIB", None)
    os.environ.pop("Platform", None)
    args, hashes, expected = oracle(out)
    host = opt.host.resolve()
    host_hash = digest(host)
    actual = run([host, *args], out, "native")
    check_sites(actual, hashes.values())
    for reference, native in zip(expected, actual, strict=True):
        require(native == reference, f"Different binding\n  .NET {reference}\n  NovaCLR {native}")
    check_controls((out / "native.log").read_text(encoding="utf-8"), expected[5:])
    hashes[host] = host_hash
    require(all(digest(path) == value for path, value in hashes.items()), "inputs changed during test")
    with (out / "record.sha256").open("w", encoding="ascii", newline="") as record:
        for path, value in hashes.items():
            key = path.relative_to(out).as_posix() if path.is_relative_to(out) else path.name
            record.write(f"{value}  {key}\n")
        for key in ("oracle/bin/Release/net10.0/Oracle.dll", "platform.txt", "oracle.tsv",
                    "native.tsv", "oracle.log", "native.log"):
            record.write(f"{digest(out / key)}  {key}\n")
    print("PASS isolated contexts, 5 pinned images, 8/8 sites, 2 get_ExitCode calls bound without execution,"
          " 13 refusals, 12 full identity rechecks")


if __name__ == "__main__":
    main()
