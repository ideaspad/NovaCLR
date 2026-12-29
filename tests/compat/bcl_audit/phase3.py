"""Exercise the third BCL migration on the same plain and audited Windows x64 hosts."""
import argparse
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
CASES = ("math", "width", "exception", "exception_stack", "mixed", "depth", "identity", "callback")


def run(directory, name, *command):
    log = directory / (name + ".log")
    with log.open("xb") as stream:
        result = subprocess.run(command, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT, timeout=900)
    if result.returncode:
        raise SystemExit(f"{name} failed ({result.returncode}), see {log}")
    print(f"PASS {name}  {log}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path, help="built tests/compat/priority directory")
    parser.add_argument("--runtime", required=True, type=Path, help="Microsoft.NETCore.App/10.0.14")
    parser.add_argument("--out", required=True, type=Path, help="new directory, retained on failure")
    options = parser.parse_args()
    hosts, runtime, out = (p.resolve() for p in (options.hosts, options.runtime, options.out))
    out.mkdir(parents=True)
    run(out, "services", hosts / "bcl_linked_services.exe", runtime / "System.Private.CoreLib.dll")
    for name in CASES:
        run(out, name, sys.executable, "-B", HERE / f"{name}_cases.py",
            "--hosts", hosts, "--runtime", runtime, "--out", out / name)
    run(out, "graph_limits", sys.executable, "-B", HERE / "graph_limits.py",
        "--hosts", hosts, "--runtime", runtime, "--out", out / "graph_limits")
    run(out, "proof", sys.executable, "-B", HERE / "math_proof.py", "--runtime", runtime,
        "--out", out / "math", "--report", out / "proof")
    run(out, "mutations", hosts / "bcl_linked_mutations.exe", runtime, out)
    run(out, "proof-rejections", sys.executable, "-B", HERE / "test_math_mutations.py",
        "--runtime", runtime, "--out", out / "math")
    run(out, "service-rejection", sys.executable, "-B", HERE / "service_cases.py", "--hosts", hosts,
        "--runtime", runtime, "--out", out / "service-rejection", "--math", out / "math")


if __name__ == "__main__":
    main()
