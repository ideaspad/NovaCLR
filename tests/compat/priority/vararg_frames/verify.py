"""Test real managed varargs and recovery. Require execution unless explicitly checking the old rejection."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31-1)


def run(work, *cmd, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(cmd, cwd=work, env=env, capture_output=True, timeout=240)
    if result.returncode != code:
        raise RuntimeError((result.returncode, result.stdout[-1600:], result.stderr[-1600:]))
    return result.stdout.decode("utf8").splitlines(), result.stderr.decode("utf8").splitlines()


def verify(args):
    out = args.output.resolve()
    out.mkdir(parents=True)
    run(out, "dotnet", "build", HERE / "Varargs.csproj", "-c", "Release", "--nologo",
        "--artifacts-path", out, "-m:1", "-p:NuGetAudit=false")
    source = out / "bin/Varargs/release/Varargs.dll"
    dll = out / source.name
    dll.write_bytes(source.read_bytes())
    lines, errors = run(out, "dotnet", "--fx-version", "10.0.14", source)
    if errors or lines != ["3\t4\t2\t-2147483645\t-2147483646"]:
        raise ValueError("unexpected vararg reference")
    rows = [f"ActiveArgs\t{name}\t{lines[0]}" for name in ("Fetch", "Control")]
    (out / "cases.tsv").write_bytes(("\n".join(rows) + "\n").encode("ascii"))
    expected = ["PASS ActiveArgs::Control 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
    failures = []
    if args.expect_unsupported:
        for x, value in zip(INPUTS, lines[0].split("\t"), strict=True):
            failures.append(f"ActiveArgs::Fetch input={x} expected={value} actual=-2147483648 status=5")
            failures.append("  invoke: 0x06000001 IL_0002: cannot resolve MemberRef call [Varargs.dll!ActiveArgs.Fetch]")
    else:
        expected.insert(0, "PASS ActiveArgs::Fetch 5")
    for label, host in (("native", args.native), ("plain", args.plain)):
        extra = ["raw.tsv"] if label == "native" else []
        stdout, stderr = run(out, host.resolve(strict=True), dll.name, "cases.tsv", *extra,
                             code=int(args.expect_unsupported))
        (out / (label + ".log")).write_bytes(("\n".join(stdout + stderr) + "\n").encode("utf8"))
        if stdout != expected or stderr != failures or source.read_bytes() != dll.read_bytes():
            raise ValueError(f"{label} execution, diagnostics or recovery changed")
    if args.expect_unsupported and (out / "raw.tsv").stat().st_size:
        raise ValueError("unexpected call trace")
    print("Varargs.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("Both hosts:", "5 unsupported vararg calls, 5 successful controls" if args.expect_unsupported
          else "5 successful vararg calls and 5 successful controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "plain"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--expect-unsupported", action="store_true",
                        help="Assert the dev.20261218.14 rejection and check recovery, without counting success")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output is not None:
        verify(args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-varargs-") as folder:
            args.output = Path(folder) / "run"
            verify(args)
