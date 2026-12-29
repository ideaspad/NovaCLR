"""TASK-054. Fresh capture from a configured MSVC build, or validate a frozen capture."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from paths import require, verify_runtime
from probe import probe
from report import report


def run(*args, output=None, cwd=ROOT, timeout=1800):
    result = subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE if output else None,
                            check=True, timeout=timeout)
    if output:
        output.write_bytes(result.stdout)


def capture(work, runtime, hosts):
    verify_runtime(runtime)
    plain = hosts / "priority_plain.exe"
    audit = hosts / "bcl_audit_host.exe"
    for name in ("compat_priority", "priority_verify", "bcl_audit_host", "priority_plain"):
        require((hosts / (name + ".exe")).is_file(), f"missing host: {name}")
    work.mkdir(parents=True)
    for project, folder in ((ROOT / "tools/compat/bcl_audit/Scan.csproj", "artifacts"),
                            (HERE / "Routes.csproj", "routes")):
        run("dotnet", "build", project, "--artifacts-path", work / folder, "-c", "Release",
            "-p:NuGetAudit=false")
    run("dotnet", "exec", "--fx-version", "10.0.14", work / "artifacts/bin/Scan/release/Scan.dll",
        runtime, work / "scan.jsonl")
    routes = work / "routes/bin/Routes/release/Routes.dll"
    run("dotnet", "exec", "--fx-version", "10.0.14", routes, output=work / "oracle.tsv")
    cases = (work / "oracle.tsv").read_text(encoding="utf-8").splitlines()
    require(len(cases) == 6, "unexpected oracle")
    for name, records in (("routes.tsv", cases[:3]), ("vb-oracle.tsv", cases[3:])):
        (work / name).write_text("\n".join(records) + "\n", encoding="ascii")
    for host, extra in ((plain, []), (audit, [work / "route-trace.tsv"])):
        run(host, routes, work / "routes.tsv", *extra, output=work / (host.stem + ".log"))
    require((work / "priority_plain.log").read_bytes() == (work / "bcl_audit_host.log").read_bytes(),
            "route output mismatch")
    probe(plain, runtime, work)
    priority = work / "priority"
    dependency = runtime / "Microsoft.VisualBasic.Core.dll"
    run(sys.executable, "-B", HERE.parent / "priority/verify.py", "--native", hosts / "compat_priority.exe",
        "--plain", plain, "--verifier", hosts / "priority_verify.exe", "--output", priority,
        "--dependency", dependency, output=work / "verify.log")
    run(audit, "--load", dependency, "--load", runtime / "System.Runtime.dll",
        "--load", runtime / "System.Private.CoreLib.dll", priority / "Priority.dll",
        priority / "cases.tsv", priority / "audit.tsv", priority / "managed.tsv",
        output=priority / "audit.log")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--hosts", type=Path, help="directory containing the four built hosts")
    mode.add_argument("--replay", type=Path, help="previous capture; does not run the VM")
    parser.add_argument("--out", required=True, type=Path, help="new output directory")
    parser.add_argument("--ref", type=Path, help="existing reference and protected directories")
    parser.add_argument("--runtime", type=Path, default=Path(os.environ.get("ProgramFiles", "")) /
                        "dotnet/shared/Microsoft.NETCore.App/10.0.14")
    args = parser.parse_args()
    target = args.out.resolve()
    require(not target.exists(), "output already exists")
    run(sys.executable, "-B", HERE / "test_paths.py")
    run(sys.executable, "-B", HERE / "test_baseline.py")
    run(sys.executable, "-B", HERE / "test_linked_events.py")
    run(sys.executable, "-B", HERE / "test_linked_returns.py")
    run(sys.executable, "-B", HERE / "test_value_returns.py")
    run(sys.executable, "-B", HERE / "test_scale_returns.py")
    run(sys.executable, "-B", HERE / "test_mixed_returns.py")
    run(sys.executable, "-B", HERE / "test_signed_returns.py")
    target.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix="task054-", dir=target.parent))
    print("Working directory (retained on failure):", stage, flush=True)
    if args.ref:
        ref = args.ref.resolve()
    else:
        ref = stage / "ref"
        run(sys.executable, "-B", ROOT / "tools/compat/surface/run.py", "--out", ref / "reference")
        run(sys.executable, "-B", ROOT / "tools/compat/coverage/protected.py", "--out", ref / "protected")
    runtime = args.runtime.resolve()
    if args.replay:
        work = args.replay.resolve()
    else:
        work = stage / "capture"
        capture(work, runtime, args.hosts.resolve())
    report(work, runtime, ref, stage / "report")
    stage.rename(target)
    print("TASK-054 validated", target / "report", "REPLAY" if args.replay else "FRESH")


if __name__ == "__main__":
    main()
