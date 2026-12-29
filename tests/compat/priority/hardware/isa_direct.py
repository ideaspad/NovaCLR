"""Compile and check the Task 034 software ISA exception suite independently.

The public methods of IsaCases are direct calls with default operands. Matching
the reference requires entering the PlatformNotSupportedException handler on
each of the five inputs. This does not test hardware arithmetic or CpuId.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path

import isa
from isa import digest, require


HERE = Path(__file__).resolve().parent
WORKLIST = "384d6e3c87f64c1efb97f2c05e911040535530a05a9806fbd30de27d0f4b8c73"
COUNT = 7258
VERSION = "10.0.14"
SDK = "10.0.403"
IMAGE = "priority/Isa.dll"
CASES = "reference.out"
TRACE = ("caller", "site", "opcode", "token", "entry", "method")
LOCK = {
    IMAGE: "0ee4714cc954d760d8bd75b30f75605ad555213d85e3d40ef9a2582c7df81e12",
    CASES: "df3fa3699d5b594640daf4b894b8fe4ccc3e6cce4c63d8d2ac463129afe8715e",
    "calls.out": "8020ef4dcdda9669fab65d0def59f5b5240c7b4d58affef230406d58b2fc1d18",
    "members.csv": "009bb2d0b381a412d1de66ea31d7d14eef08d61f0d77aaed080d5644e57b00fb",
    "Program.cs": "a7ea08814039606766586f1cbd7f3022546cafd1787b8ed693bcf0095a49f9ce",
    "Isa.csproj": "b55940addb05f6ef91504aacb039e69d1c197de9f56b564c31564dd765e5b36f",
}


def inventory():
    data = (HERE / "isa26.csv").read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() == WORKLIST, "changed ISA inventory")
    rows = list(csv.DictReader(data.decode("utf-8").splitlines()))
    require(len(rows) == COUNT, "missing ISA inventory")
    return rows


def environment():
    return {k: v for k, v in os.environ.items() if k.upper() not in
            {"PLATFORM", "LIB", "COMPLUS_ENABLEHWINTRINSIC", "DOTNET_ENABLEHWINTRINSIC"}}


def validate_results(rows, table):
    require(len(table) == COUNT, "incomplete reference table")
    for i, (row, line) in enumerate(zip(rows, table, strict=True)):
        probe = f"M{i:04d}"
        require(line.split("\t") == ["IsaCases", probe, *(str(~x) for x in isa.INPUTS)],
                "expected managed platform exception in " + probe)
        row["probe"] = probe


def build(directory):
    directory = directory.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    require(not any(directory.iterdir()), "output directory must be empty")
    rows = inventory()
    env = environment()
    sdk = isa.execute(directory, "sdk", ["dotnet", "--version"], env)
    require(sdk.returncode == 0 and sdk.stdout.strip().decode() == SDK, "SDK version mismatch")
    isa.emit(directory, rows)
    cmd = ["dotnet", "build", "Isa.csproj", "-c", "Release", "-m:1", "-p:NuGetAudit=false", "--nologo"]
    require(isa.execute(directory, "build", cmd, env).returncode == 0, "build.out")
    image = directory / "bin/Release/net10.0/Isa.dll"
    isa.verify_calls(directory, image, rows, env)
    require(digest(directory / IMAGE) == digest(image), "inspected image mismatch")
    reference = isa.execute(directory, "reference", ["dotnet", "--fx-version", VERSION, image],
                            dict(env, DOTNET_EnableHWIntrinsic="0"))
    require(reference.returncode == 0 and not reference.stderr, "reference.err")
    validate_results(rows, reference.stdout.decode("ascii").splitlines())
    with (directory / "members.csv").open("x", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    checked_input(directory)
    return rows


def checked_input(directory):
    """Require the deterministic image and exact SRM output of the .26 probe."""
    for path, sha in LOCK.items():
        require(digest(directory / path) == sha, "changed probe file " + path)
    require(not (directory / "reference.err").read_bytes(), "reference stderr")
    require((directory / "sdk.out").read_text(encoding="ascii").strip() == SDK, "SDK version mismatch")
    with (directory / "members.csv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream))
    require(len(rows) == COUNT, "missing probe")
    validate_results(rows, (directory / CASES).read_text(encoding="ascii").splitlines())
    for member, row in zip(inventory(), rows, strict=True):
        require(member.items() <= row.items(), "unexpected probe member")
    return rows


def site(row):
    caller = "IsaCases::" + row["probe"]
    return "\t".join((caller, row["site"], "28", row["member_ref"], caller, row["method_token"]))


def output(rows):
    lines = [f"PASS IsaCases::{row['probe']} 5" for row in rows]
    lines.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(isa.INPUTS)} exceptions=0")
    return lines


def check_raw(run, rows):
    # The consumer calls each entry for the five inputs in order. An empty
    # trace even with a matching return is never evidence for a declaration.
    traces = [site(row) for row in rows]
    with (run / "raw.tsv").open(encoding="ascii") as stream:
        for trace in traces:
            for value in isa.INPUTS:
                require(stream.readline() == trace + "\n", f"unexpected trace for {trace} input {value}")
        require(not stream.read(1), "extra raw trace")
    return ("\t".join(TRACE) + "\n" + "\n".join(traces) + "\n").encode("ascii")


def host_digests(plain, native):
    hosts = {"plain": digest(plain), "traced": digest(native)}
    require(hosts["plain"] != hosts["traced"], "same plain and traced host")
    return hosts


def summary(directory, run, plain, native):
    rows = checked_input(directory)
    hosts = host_digests(plain, native)
    expected = output(rows)
    for name in hosts:
        require(not (run / (name + ".err")).read_bytes(), name + " stderr")
        lines = (run / (name + ".out")).read_text(encoding="ascii").splitlines()
        require(lines == expected, "incomplete or mismatched " + name + " output")
    require((run / "plain.out").read_bytes() == (run / "traced.out").read_bytes(), "host disagreement")
    require((run / "trace.tsv").read_bytes() == check_raw(run, rows), "incorrect site table")
    return {"schema": 1, "sdk": SDK, "reference": VERSION, "DOTNET_EnableHWIntrinsic": "0",
            "worklist_sha256": WORKLIST, "methods": COUNT, "inputs": COUNT * len(isa.INPUTS),
            "exception": "System.PlatformNotSupportedException",
            "dll_sha256": digest(directory / IMAGE), "cases_sha256": digest(directory / CASES),
            "members_sha256": digest(directory / "members.csv"), "calls_sha256": digest(directory / "calls.out"),
            "plain_sha256": hosts["plain"], "native_sha256": hosts["traced"],
            "stdout_sha256": digest(run / "plain.out"), "raw_sha256": digest(run / "raw.tsv"),
            "trace_sha256": digest(run / "trace.tsv")}


def encode(report):
    return (json.dumps(report, indent=2, sort_keys=True) + "\n").encode("ascii")


def verify(directory, run, plain, native):
    """Check a retained run against its inputs and independently supplied hosts."""
    expected = summary(directory, run, plain, native)
    require((run / "summary.json").read_bytes() == encode(expected), "ISA run summary mismatch")
    return expected


def collect(directory, run, plain, native):
    directory, run = directory.resolve(), run.resolve()
    plain, native = plain.resolve(), native.resolve()
    rows = checked_input(directory)
    before = host_digests(plain, native)
    run.mkdir(parents=True)
    results = {}
    for name, host in (("plain", plain), ("traced", native)):
        cmd = [host, directory / IMAGE, directory / CASES]
        if name == "traced":
            cmd.append(run / "raw.tsv")
        results[name] = isa.execute(run, name, cmd, environment()).returncode
    require(results == {"plain": 0, "traced": 0}, f"ISA host failure {results}")
    require(host_digests(plain, native) == before, "changed host during run")
    (run / "trace.tsv").write_bytes(check_raw(run, rows))
    (run / "summary.json").write_bytes(encode(summary(directory, run, plain, native)))
    return verify(directory, run, plain, native)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("build", "collect", "verify"))
    parser.add_argument("--directory", required=True, type=Path)
    for name in ("run", "plain", "native"):
        parser.add_argument("--" + name, type=Path)
    args = parser.parse_args()
    if args.mode == "build":
        build(args.directory)
        checked_input(args.directory)
        print("Verified", COUNT, "ISA exception probes on the .NET software reference")
        return
    if not all((args.run, args.plain, args.native)):
        parser.error("collect and verify require --run, --plain and --native")
    operation = collect if args.mode == "collect" else verify
    print(encode(operation(args.directory, args.run, args.plain, args.native)).decode("ascii"))


if __name__ == "__main__":
    main()
