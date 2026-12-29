"""Verify constant reflection and typed field-load exceptions, or reproduce .15."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2**31, 2**31 - 1)
FIELDS = "36736e578c960cf6bcfe69c6f13673b98ce168baf35dd46044fb7de6ea76fb1c"
IMAGE = "383e5bd31bb377692f3843153ef4aea0d1955ec73c75555e94bc186a29262fd6"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inventory(source):
    fields = (HERE / "fields.tsv").read_bytes().replace(b"\r\n", b"\n")
    if hashlib.sha256(fields).hexdigest() != FIELDS:
        raise ValueError("literal manifest changed")
    expected = [tuple(line.split("\t")) for line in fields.decode().splitlines()]
    if source:
        with source.open(encoding="utf-8-sig", newline="") as stream:
            actual = [(r["task"], r["assembly_identity"], r["type"], r["name"], r["signature"])
                      for r in csv.DictReader(stream) if r["scope"] == "public" and r["kind"] == "field"
                      and (r["signature"] == "Char" or r["signature"].startswith("valuetype "))]
        if sorted(expected) != sorted(actual):
            raise ValueError("expected the same 46 literal declarations in TASK-024-033.csv")


def run(output, label, *command, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(command, cwd=output, env=env, capture_output=True, timeout=180)
    (output / f"{label}.out").write_bytes(result.stdout)
    (output / f"{label}.err").write_bytes(result.stderr)
    if result.returncode != code:
        raise RuntimeError(f"{label} exit {result.returncode}, expected {code}. Inspect {output}")
    return result.stdout.decode("utf8").splitlines(), result.stderr.decode("utf8").splitlines()


def rejection_oracle(rows):
    names = [f"{prefix}{i:02d}" for i in range(46) for prefix in "RF"] + ["LocalRaw", "Control"]
    cases, errors = [], []
    for index, (name, line) in enumerate(zip(names, rows, strict=True), 1):
        method, token, body, *results = line.split("\t")
        if method != name or token != f"{0x06000000 + index:08X}" or len(results) != 5:
            raise ValueError(f"unexpected reference row {line}")
        il = bytes.fromhex(body)
        if name.startswith("F"):
            # ldsfld MemberRef, ldarg.0, xor, ret. There is no numeric .NET
            # result. Zero only fills the integer-only host input column.
            field = 0x0A000004 + int(name[1:])
            if il != b"\x7e" + field.to_bytes(4, "little") + b"\x02\x61\x2a":
                raise ValueError(f"{name} missing its ldsfld token")
            if results != ["MissingFieldException"] * 5:
                raise ValueError(f"{name} unexpectedly has storage")
            results = ["0"] * 5
        elif name == "Control":
            if list(map(int, results)) != list(INPUTS):
                raise ValueError("control failed")
        else:
            # ldtoken, GetTypeFromHandle, ldstr, GetField, GetRawConstantValue,
            # unbox.any, ldarg.0, xor, ret. Reject any replacement by ldc.i4.
            if len(il) != 33 or il[:30:5] != bytes.fromhex("D028726F6FA5") or (
                    il[20:25] != bytes.fromhex("6F0300000A") or il[30:] != bytes.fromhex("02612A")):
                raise ValueError(f"unexpected reflection IL in {name}")
            if [int(results[0]) ^ x for x in INPUTS] != list(map(int, results)):
                raise ValueError(f"unexpected reference results for {name}")
        cases.append("\t".join(["LiteralAccess", name, *results]))
        if name == "Control":
            continue
        reason = ("IL_0014: unbound external method" if name == "LocalRaw"
                  else "IL_0000: unsupported IL opcode")
        for x, expected in zip(INPUTS, results, strict=True):
            sentinel = 2**31 - 1 if int(expected) == -(2**31) else -(2**31)
            errors.append(f"LiteralAccess::{name} input={x} expected={expected} actual={sentinel} status=5")
            errors.append(f"  invoke: 0x{token} {reason} [LiteralAccess.dll!LiteralAccess.{name}]")
    return ("\n".join(cases) + "\n").encode("ascii"), errors


def verify_rejections(args):
    inventory(args.inventory)
    out = args.output.resolve()
    out.mkdir(parents=True)
    run(out, "build", "dotnet", "build", HERE / "Generator.csproj", "-c", "Release",
        "--artifacts-path", out, "-m:1", "-p:NuGetAudit=false")
    rows, stderr = run(out, "oracle", "dotnet", "--fx-version", "10.0.14",
                       out / "bin/Generator/release/Generator.dll", HERE / "fields.tsv")
    dll = out / "LiteralAccess.dll"
    if stderr or digest(dll) != IMAGE:
        raise ValueError("unexpected reference assembly or diagnostics")
    cases, expected = rejection_oracle(rows)
    (out / "cases.tsv").write_bytes(cases)
    passed = ["PASS LiteralAccess::Control 5", "NovaCLR priority methods=94 rows=470 exceptions=0"]
    report = {"assembly_sha256": IMAGE, "fields_sha256_lf": FIELDS, "fields": 46,
              "reference": {"runtime": "10.0.14", "raw_values": 230, "ldsfld_missing_field": 230},
              "direct_credits_added": 0, "hosts": {}}
    for label, path in (("native", args.native), ("plain", args.plain)):
        host = path.resolve(strict=True)
        trace = ["raw.tsv"] if label == "native" else []
        actual, errors = run(out, label, host, dll.name, "cases.tsv", *trace, code=1)
        if actual != passed or errors != expected or digest(dll) != IMAGE or (out / "cases.tsv").read_bytes() != cases:
            raise ValueError(f"unexpected status, diagnostics, input changes or recovery on {label}")
        report["hosts"][label] = {"sha256": digest(host), "raw_status_5": 230, "ldsfld_status_5": 230,
                                  "local_raw_unbound": 5, "control_pass": 5}
    trace = (out / "raw.tsv").read_text(encoding="ascii").splitlines()
    row = "LiteralAccess::Control\tIL_0000\t7E\t0A000032\tLiteralAccess::Control\t0600005E"
    if trace != [row] * 5:
        raise ValueError("expected only string.Empty loads in the execution trace")
    report["artifacts"] = {name: digest(out / name) for name in
                           ("oracle.out", "cases.tsv", "native.out", "native.err", "plain.out", "plain.err", "raw.tsv")}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print("46 reflection paths and 46 field loads rejected on each host. No direct credits.")


def verify(args):
    if args.expect_unsupported:
        verify_rejections(args)
    else:
        import accept
        accept.verify(args, storage=args.storage)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for parameter in ("native", "plain"):
        parser.add_argument("--" + parameter, type=Path, required=True)
    parser.add_argument("--output", type=Path, help="fresh directory for the evidence")
    parser.add_argument("--inventory", type=Path, help="compare fields with the saved TASK-024-033.csv")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--storage", action="store_true", help="check ldsflda and stsfld for all 46 fields")
    mode.add_argument("--expect-unsupported", action="store_true", help="reproduce .15 diagnostic failures")
    options = parser.parse_args()
    if options.output is not None:
        verify(options)
    else:
        temp = Path(tempfile.mkdtemp(prefix="novaclr-literal-"))
        options.output = temp / "run"
        try:
            verify(options)
        except BaseException:
            print(f"Retained literal evidence: {options.output}")
            raise
        shutil.rmtree(temp)
