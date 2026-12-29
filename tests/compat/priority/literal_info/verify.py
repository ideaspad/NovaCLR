"""Compare FieldInfo members for the 46 priority literals with .NET 10.0.14."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FIELDS = "36736e578c960cf6bcfe69c6f13673b98ce168baf35dd46044fb7de6ea76fb1c"
IMAGE = "8a2738c219da0feea93a3ac73b0f197f5b0994f2c977beafd122986260f1c51f"
INPUTS = (0, 1, -1, -2**31, 2**31 - 1)
MEMBERS = ("Literal", "Static", "Init", "Flags", "Value", "Type")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(out, label, *args, exit_code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    proc = subprocess.run(args, cwd=out, env=env, capture_output=True, timeout=240)
    (out / (label + ".out")).write_bytes(proc.stdout)
    (out / (label + ".err")).write_bytes(proc.stderr)
    if proc.returncode != exit_code or (not exit_code and proc.stderr):
        raise RuntimeError(f"{label} exit {proc.returncode}, expected {exit_code}. Inspect {out}")
    return proc.stdout.decode().splitlines(), proc.stderr.decode().splitlines()


def generate(out):
    data = (HERE.parent / "literal_access/fields.tsv").read_bytes().replace(b"\r\n", b"\n")
    if hashlib.sha256(data).hexdigest() != FIELDS:
        raise ValueError("unexpected literal inventory")
    (out / "fields.tsv").write_bytes(data)
    for name in ("Generator.csproj", "Program.cs"):
        shutil.copyfile(HERE / name, out / name)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": "10.0.403", "rollForward": "disable"}}))
    (out / "NuGet.Config").write_text("<configuration><packageSources><clear /></packageSources></configuration>")
    run(out, "build", "dotnet", "build", "Generator.csproj", "-c", "Release", "--nologo", "-o", "app",
        "--configfile", "NuGet.Config", "-m:1", "-p:NuGetAudit=false")
    oracle, _ = run(out, "oracle", "dotnet", "--fx-version", "10.0.14", "app/Generator.dll", "fields.tsv")
    if digest(out / "LiteralInfo.dll") != IMAGE or digest(out / "fields.tsv") != FIELDS:
        raise ValueError("unexpected generated image or changed input")
    names = [f"{member}{i:02}" for i in range(46) for member in MEMBERS] + ["ReadOnlyValue", "Control"]
    cases = []
    for rid, (name, row) in enumerate(zip(names, oracle, strict=True), 1):
        actual, token, body, *values = row.split("\t")
        if actual != name or token != f"{0x06000000 + rid:08X}" or len(values) != 5:
            raise ValueError(f"unexpected reference method {row}")
        if [int(values[0]) ^ x for x in INPUTS] != list(map(int, values)):
            raise ValueError(f"unexpected reference values for {name}")
        if not body.startswith("D0") or not body.endswith("02612A"):
            raise ValueError(f"unexpected reference IL for {name}")
        cases.append((name, token, values))
    return cases[:-2], cases[-2:]


def expected_trace(name, token):
    entry = f"LiteralInfo::{name}"
    calls = [(5, "28", 1), (15, "6F", 2)]
    if name == "Control":
        calls.append((20, "6F", 10))
    elif name.startswith(("Value", "Type", "ReadOnly")):
        calls.append((21, "6F", 7))
        if name.startswith("Type"):
            calls.extend([(26, "6F", 8), (36, "28", 1), (41, "28", 9)])
    else:
        calls.append((20, "6F", 3 + MEMBERS.index(name[:-2])))
    return [f"{entry}\tIL_{offset:04X}\t{op}\t0A{member:06X}\t{entry}\t{token}"
            for offset, op, member in calls]


def verify_group(out, hosts, cases, baseline, negative):
    prefix = "reject-" if negative else ""
    vector = out / ("reject.tsv" if negative else "cases.tsv")
    payload = "".join("\t".join(["LiteralInfo", name, *values]) + "\n" for name, _, values in cases)
    vector.write_bytes(payload.encode("ascii"))
    passed, errors, trace = [], [], []
    for name, token, values in cases:
        # .19 rejects the operation at bind time. Once bound, ordinary storage
        # is still unsupported, and must not be mistaken for a literal value.
        if name != "Control" and (baseline or negative):
            offset = 21 if name.startswith(("Value", "Type", "ReadOnly")) else 20
            message = "unbound external method" if baseline else "GetValue requires a literal field"
            for x, value in zip(INPUTS, values, strict=True):
                sentinel = 2**31 - 1 if int(value) == -(2**31) else -(2**31)
                errors.append(f"LiteralInfo::{name} input={x} expected={value} actual={sentinel} status=5")
                errors.append(f"  invoke: 0x{token} IL_{offset:04X}: {message} [LiteralInfo.dll!LiteralInfo.{name}]")
        else:
            passed.append(f"PASS LiteralInfo::{name} 5")
        if not baseline or name == "Control":
            trace.extend(expected_trace(name, token) * len(INPUTS))
    passed.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * len(INPUTS)} exceptions=0")
    raw = out / (prefix + "raw.tsv")
    for label, host in hosts.items():
        extra = [raw.name] if label == "native" else []
        actual, diagnostics = run(out, prefix + label, host, "LiteralInfo.dll", vector.name, *extra,
                                  exit_code=int(bool(errors)))
        if (actual != passed or diagnostics != errors or digest(out / "LiteralInfo.dll") != IMAGE
                or vector.read_bytes() != payload.encode("ascii")):
            raise ValueError(f"unexpected {prefix}{label} results, diagnostics or input changes")
    if raw.read_text(encoding="ascii").splitlines() != trace:
        raise ValueError(f"unexpected trace in {raw}")
    return {"methods": len(cases), "rows_per_host": len(cases) * len(INPUTS),
            "status_5_per_host": len(errors) // 2, "trace_rows": len(trace)}


def verify(args):
    out = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="literal-info-"))
    if args.output:
        out.mkdir(parents=True)
    print(f"Evidence directory {out}", flush=True)
    hosts = {"native": args.native.resolve(strict=True), "plain": args.plain.resolve(strict=True)}
    if hosts["native"].samefile(hosts["plain"]):
        raise ValueError("expected different traced and plain hosts")
    good, bad = generate(out)
    report = {"sdk": "10.0.403", "runtime": "10.0.14", "fields": 46, "direct_credits_added": 0,
              "expect_unsupported": args.expect_unsupported, "hosts": {k: digest(v) for k, v in hosts.items()}}
    report["positive"] = verify_group(out, hosts, good, args.expect_unsupported, False)
    report["negative"] = verify_group(out, hosts, bad, args.expect_unsupported, True)
    report["artifacts"] = {f.name: digest(f) for f in sorted(out.iterdir()) if f.is_file()}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(report["positive"], report["negative"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("native", "plain"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--output", type=Path, help="fresh evidence directory")
    parser.add_argument("--expect-unsupported", action="store_true", help="reproduce .19 unbound calls")
    verify(parser.parse_args())
