"""Native-only rejection checks. Never execute this image under a framework CLR."""
import argparse
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
REJECTIONS = (
    ("Empty", "06000001", "IL_0013", "contract failure requires a managed listener and a valid kind"),
    ("Returning", "06000002", "IL_0023", "terminal contract failures are not supported"),
)


def check_trace(path):
    events = []
    for row in path.read_text(encoding="ascii").splitlines():
        caller, offset, op, token, entry, method = row.split("\t")
        if (op, token) == ("28", "0A00000E"):
            events.append((entry, "trigger", method, offset))
        if (op, token) == ("28", "0A000010"):
            events.append((entry, "write", method, offset))
        if caller == "ContractGuard+ReturningListener::WriteLine" and op == "80":
            events.append((entry, "delivered", method, offset))
    expected = []
    for name, method, offset, _ in REJECTIONS:
        entry = f"ContractGuard::{name}"
        for _ in INPUTS:
            expected.append((entry, "trigger", method, offset))
            if name == "Returning":
                expected.append((entry, "delivered", "06000005", "IL_000F"))
        for _ in INPUTS:
            expected.append(("ContractGuard::Control", "write", "06000003", "IL_0026"))
            expected.append(("ContractGuard::Control", "delivered", "06000005", "IL_000F"))
    if events != expected:
        raise ValueError(f"unexpected rejection or recovery order {events}")


def check_host(work, host, image, traced):
    args = ["raw.tsv"] if traced else []
    result = subprocess.run([host, image, "checks.tsv", *args], cwd=work, stdin=subprocess.DEVNULL,
                            capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60)
    (work / (host.stem + ".stdout")).write_text(result.stdout, encoding="utf-8")
    (work / (host.stem + ".stderr")).write_text(result.stderr, encoding="utf-8")
    # This consumer reports a mismatch for any non-zero ABI result. Only
    # accept its ordinary mismatch exit with all ten precise diagnostics.
    summary = ["PASS ContractGuard::Control 5"] * 2 + ["NovaCLR priority methods=4 rows=20 exceptions=0"]
    expected = []
    for name, method, offset, reason in REJECTIONS:
        for value in INPUTS:
            expected.append(f"ContractGuard::{name} input={value} expected=0 actual=-2147483648 status=5")
            expected.append(f"  invoke: 0x{method} {offset}: {reason} [ContractGuard.dll!ContractGuard.{name}]")
    if result.returncode != 1 or result.stdout.splitlines() != summary or result.stderr.splitlines() != expected:
        raise ValueError(f"{host.name} failed ({result.returncode})\n{result.stdout}\n{result.stderr}")
    if traced:
        check_trace(work / "raw.tsv")
    print(f"{host.stem} rejected=10 status=5 recovered=10")


def verify(work, native, plain):
    # Compile a library only. There is no managed oracle for these paths.
    subprocess.run(["dotnet", "build", HERE / "ContractGuard.csproj", "--artifacts-path", work, "-c", "Release",
                    "--nologo", "-m:1", "-p:NuGetAudit=false"], cwd=work, check=True, timeout=180)
    image = work / "bin/ContractGuard/release/ContractGuard.dll"
    with (work / "checks.tsv").open("x", encoding="ascii", newline="\n") as stream:
        for name, *_ in REJECTIONS:
            print("ContractGuard", name, *([0] * len(INPUTS)), sep="\t", file=stream)
            print("ContractGuard", "Control", *(x ^ 1 for x in INPUTS), sep="\t", file=stream)
    check_host(work, plain, image, False)
    check_host(work, native, image, True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    native, plain = (host.resolve(strict=True) for host in (args.native, args.plain))
    if native.stem != "compat_priority" or plain.stem != "priority_plain":
        parser.error("use only the instrumented and plain NovaCLR priority consumers")
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
        verify(folder, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-contract-rejection-") as folder:
            verify(Path(folder), native, plain)
