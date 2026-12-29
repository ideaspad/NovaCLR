"""Check contract notification while a managed listener throws. Isolated child only."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from string_framework import framework_args
sys.path.pop(0)

HERE = Path(__file__).resolve().parent
ENTRY = "ContractCases::ListenerFailure"
FIXTURE = "44784215ccc265f9025b5c88866d92d0d69fc196fcbc82ef317f28419b7972ef"


def run(work, *command):
    result = subprocess.run(command, cwd=work, stdin=subprocess.DEVNULL, capture_output=True,
                            timeout=180, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{command} failed ({result.returncode})\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines()


def check(work, native, plain):
    if os.name != "nt":
        raise RuntimeError("Only the reviewed Windows x64 runtime is supported")
    if any(os.environ.get(name) for name in (
            "DOTNET_STARTUP_HOOKS", "DOTNET_ADDITIONAL_DEPS", "DOTNET_SHARED_STORE",
            "COR_ENABLE_PROFILING", "CORECLR_ENABLE_PROFILING", "DOTNET_DiagnosticPorts")):
        raise RuntimeError("Require a clean process without injected hooks or profilers")
    run(work, "dotnet", "build", HERE / "oracle/Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    command = ("dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    first = ["10.0.14 listener verified"]
    if run(work, *command, "--preflight") != first:
        raise ValueError("reference preflight failed")
    if run(work, *command, "--isolated-reference") != first + ["listener propagated 5 failures"]:
        raise ValueError("unexpected reference result")
    dll = work / "ContractRefs.dll"
    if hashlib.sha256(dll.read_bytes()).hexdigest() != FIXTURE:
        raise ValueError("reference changed")
    site, = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    caller, offset, op, token, origin, method = site.split("\t")
    if (caller, op, token, origin, method) != (ENTRY, "28", "0A000012", ENTRY, "06000002"):
        raise ValueError(f"unexpected contract declaration {site}")
    print("ContractRefs.dll SHA256", FIXTURE)
    if not native:
        return

    expected = [f"PASS {ENTRY} 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]
    dependencies = framework_args()
    for host, args in ((plain, []), (native, ["raw.tsv"])):
        if run(work, host, *dependencies, dll, "cases.tsv", *args) != expected:
            raise ValueError("missing successful propagation")
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    targets = []
    probes = 0
    events = []
    for row in raw:
        caller, _, opcode, member, entry, _ = row.split("\t")
        if entry != ENTRY:
            raise ValueError(f"unexpected entry {row}")
        if member == token:
            targets.append(row)
            events.append("trigger")
        if member == "0A00000C" and opcode == "28" and caller == "ContractCases::Ready":
            probes += 1
            events.append("probe")
        if member == "0A000013" and opcode == "73" and caller == "ContractCases+StopListener::WriteLine":
            events.append("exception")
    if probes != 5 or targets != [site] * 5 or events != ["probe", "exception", "trigger", "exception"] * 5:
        raise ValueError(f"invalid listener propagation trace {events}")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as out:
        print(*targets, sep="\n", file=out)
    print(f"ContractRefs raw={len(raw)} targets=5 declarations=1")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.reference_only:
        if args.native or args.plain:
            parser.error("--reference-only cannot be combined with hosts")
        native = plain = None
    else:
        if not args.native or not args.plain:
            parser.error("require --native and --plain")
        native, plain = (path.resolve(strict=True) for path in (args.native, args.plain))
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
        check(directory, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-contract-refs-") as name:
            check(Path(name), native, plain)
