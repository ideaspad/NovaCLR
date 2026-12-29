"""Exercise module initialization, local stream returns and rejected handle operations."""
import argparse
from pathlib import Path
import re
import shutil
import tempfile
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import verify

INPUTS = (0, 1, -1, -2147483648, 2147483647)
STATUS = {"Foreign": 5, "Bounds": 5, "Limit": 7, "Empty": 5, "Underflow": 5, "Unknown": 5}
ERROR = re.compile(r"NegativeCases::(\w+) input=(-?\d+) expected=0 actual=-2147483648 status=(\d+)")


def project(out, source):
    out.mkdir(parents=True)
    path = out.with_name(out.name + "-project")
    path.mkdir(parents=True)
    shutil.copyfile(HERE.parent / "Priority.csproj", path / "Priority.csproj")
    folder = HERE.parent if source == "Runtime30.cs" else HERE
    shutil.copyfile(folder / source, path / source)
    return path


def check_negative(out, hosts):
    # Build these inputs without ever invoking them on the reference runtime.
    source = project(out, "Negative.cs")
    verify.run(out, "dotnet", "build", source / "Priority.csproj", "-c", "Release",
               "--artifacts-path", out / "build", "-p:NuGetAudit=false", "-m:1")
    image = out / "Priority.dll"
    shutil.copyfile(out / "build/bin/Priority/release/Priority.dll", image)
    cases = out / "cases.tsv"
    cases.write_bytes("".join(f"NegativeCases\t{name}" + "\t0" * 5 + "\n" for name in STATUS).encode())
    expected = [(name, x, code) for name, code in STATUS.items() for x in INPUTS]
    for label, exe in hosts.items():
        args = [exe, image, cases]
        if label == "native":
            args.append(out / "raw.tsv")
        test = subprocess.run(args, cwd=out, capture_output=True, timeout=120)
        (out / (label + ".err")).write_bytes(test.stderr)
        (out / (label + ".out")).write_bytes(test.stdout)
        errors = [line for line in test.stderr.decode("utf8").splitlines() if line.startswith("NegativeCases::")]
        matches = [ERROR.fullmatch(line) for line in errors]
        if test.returncode != 1 or len(matches) != len(expected) or not all(matches):
            raise ValueError(f"{label} unexpected rejection or overwritten output")
        if [(m[1], int(m[2]), int(m[3])) for m in matches] != expected:
            raise ValueError(f"{label} status mismatch")
    print(f"Both hosts rejected {len(expected)} rows with unchanged outputs")


def check_positive(out, source, hosts):
    sample = project(out, source)
    shutil.copytree(HERE.parent / "oracle", sample / "oracle",
                    ignore=shutil.ignore_patterns("bin", "obj", "__pycache__"))
    verify.HERE = sample
    verify.verify(out, hosts["native"], hosts["plain"])
    return (out / "cases.tsv").read_text(encoding="utf-8").splitlines()


def check_stream(out, hosts):
    rows = check_positive(out, "ReturnedStream.cs", hosts)
    if rows != ["StreamCases\tReturnedStream" + "".join(f"\t{x}" for x in INPUTS)]:
        raise ValueError("unexpected .NET stream result")
    # Require the local call, allocation in the callee and use back in the caller.
    # A constant true CanRead or an identity-only fixture would miss this boundary.
    trace = [line.split("\t") for line in (out / "raw.tsv").read_text(encoding="utf-8").splitlines()]
    caller = "StreamCases::ReturnedStream"
    steps = [(caller, "28"), ("StreamCases::MakeStream", "73"), (caller, "6F")]
    if [(row[0], row[2]) for row in trace] != steps * len(INPUTS):
        raise ValueError("incomplete stream return trace")
    for call, allocation, read in zip(trace[::3], trace[1::3], trace[2::3], strict=True):
        if call[3] != allocation[5] or call[5] != read[5]:
            raise ValueError("wrong stream caller or callee token")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "plain"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    hosts = {name: getattr(args, name).resolve(strict=True) for name in ("native", "plain")}
    if hosts["native"].samefile(hosts["plain"]):
        raise ValueError("expected two distinct hosts")
    if args.output:
        output = args.output.resolve()
        output.mkdir(parents=True)
    else:
        output = Path(tempfile.mkdtemp(prefix="novaclr-runtime30-")).resolve()
        print("Test directory", output, flush=True)
    check_negative(output / "rejections", hosts)
    check_stream(output / "stream", hosts)
    if len(check_positive(output / "runtime", "Runtime30.cs", hosts)) != 8:
        raise ValueError("incomplete runtime helper probe")
    row = check_positive(output / "module", "Module.cs", hosts)
    if row != ["InitCases\tOnce" + "".join(f"\t{1 ^ x}" for x in INPUTS)]:
        raise ValueError("expected exactly one initialization")
    if not args.output:
        shutil.rmtree(output)


if __name__ == "__main__":
    main()
