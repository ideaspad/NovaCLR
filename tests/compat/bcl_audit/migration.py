"""First public-ABI migration: real Microsoft IL, denied dependencies and malformed metadata."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[3]
EVIDENCE = ROOT / "docs/evidence/bcl-054"


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def run(host, *args, status=0):
    result = subprocess.run([host, *args], capture_output=True, timeout=120)
    output = (result.stdout + result.stderr).decode("utf-8")
    require(result.returncode == status and "sentinel overwritten" not in output, output)
    return output


def verify(hosts, runtime, priority, out):
    out.mkdir(parents=True)
    plain, audit = (hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    with (EVIDENCE / "loads.csv").open(encoding="utf-8") as stream:
        locked = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    for name in ("Microsoft.VisualBasic.Core.dll", "System.Private.CoreLib.dll", "System.Net.Requests.dll"):
        require(hashlib.sha256((runtime / name).read_bytes()).hexdigest() == locked[name], name)
    vb = runtime / "Microsoft.VisualBasic.Core.dll"
    core = runtime / "System.Private.CoreLib.dll"
    dll = priority / "Priority.dll"
    original = dict((name, digest) for digest, name in
                    (line.split() for line in (EVIDENCE / "inputs.sha256").read_text().splitlines()))
    for name in ("Priority.dll", "cases.tsv"):
        require(hashlib.sha256((priority / name).read_bytes()).hexdigest() == original["priority/" + name], name)
    one = out / "one.tsv"
    row, = [r for r in (priority / "cases.tsv").read_text().splitlines() if r.startswith("Basic29Cases\tWidthint\t")]
    one.write_text(row + "\n", encoding="ascii")
    trace = out / "external.tsv"
    result = run(plain, "--load", vb, dll, one)
    require("PASS Basic29Cases::Widthint 5" in result and
            result == run(audit, "--load", vb, dll, one, trace), result)
    calls = [line.split("\t") for line in trace.read_text().splitlines()]
    expected = [("Microsoft.VisualBasic.Strings::Len", "IL_0003", "060006D1"),
                ("Microsoft.VisualBasic.Conversion::Fix", "IL_0046", "060004D1"),
                ("Microsoft.VisualBasic.Conversion::Int", "IL_0050", "060004D8")]
    actual = [(r[0], r[1], r[3]) for r in calls if r[2] == "20000"]
    require(actual == expected * 5, actual)
    for i, r in enumerate(calls):
        if r[2] == "20000":
            require(i > 0 and calls[i-1][0:3] == ["Basic29Cases::Widthint", r[1], "28"]
                    and calls[i-1][4:] == r[4:] == ["Basic29Cases::Widthint", "060001F9"], r)
    print("PASS original VB targets through Widthint, 15 external returns")
    for name, args in (("absent", []), ("unrelated", ["--load", runtime / "System.Net.Requests.dll"]),
                       ("duplicate", ["--load", vb, "--load", vb])):
        error = run(plain, *args, dll, one, status=1)
        require(error.count("status=5") == 5 and error.count("IL_0003") == 5, error)
        (out / (name + ".log")).write_text(error, encoding="utf-8")
    print("PASS absent, unrelated and duplicate dependencies rejected at first call")
    sign = out / "sign.tsv"
    sign.write_text("System.Math\tSign\t0\t1\t-1\t-1\t1\n", encoding="ascii")
    require("PASS System.Math::Sign 5" in run(plain, core, sign), "CoreLib Sign")
    print("PASS official CoreLib Math.Sign, 5 inputs")
    source = (runtime / "System.Net.Requests.dll").read_bytes()
    for label, marker, replacement in (
        ("wrong_type", b"UnsafeAccessorAttribute\0", b"X"),
        ("wrong_kind", b"UnsafeAccessorKind\0", b"X"),
        ("bad_blob", bytes.fromhex("0100010000000100540E044E616D650C") + b"get_Settings", b"\x02"),
    ):
        require(source.count(marker) == 1, f"fixture drift {label}")
        bad = out / (label + ".dll")
        bad.write_bytes(source.replace(marker, replacement + marker[1:]))
        error = run(plain, bad, one, status=1)
        require("load failed status=3" in error, error)
        (out / (label + ".log")).write_text(error, encoding="utf-8")
    print("PASS wrong attribute, wrong kind and corrupted payload denied")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", type=Path, default=Path(os.environ.get("ProgramFiles", "")) /
                        "dotnet/shared/Microsoft.NETCore.App/10.0.14")
    parser.add_argument("--priority", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.priority.resolve(), opts.out.resolve())
