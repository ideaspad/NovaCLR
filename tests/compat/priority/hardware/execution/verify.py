"""Compare managed exception dispatch and argument side effects with the software reference."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
OWNER = "IsaExecutionCases::"
# Each trace step names the calling method, opcode and target token table.
# The zero input throws before PopCount. Guard only calls get_IsSupported.
CALLS = {
    "ArgumentThrows": [("ArgumentThrows", "28", "0A")] * 4,
    "CatchBase": [("CatchBase", "28", "0A")] * 5,
    "Filter": [("Filter", "28", "0A")] * 5,
    "Guard": [("Guard", "28", "0A")] * 5,
    "HResult": [("HResult", "28", "0A"), ("HResult", "6F", "0A")] * 5,
    "Order": [("Order", "28", "06"), ("Order", "28", "06"), ("Order", "28", "0A")] * 5,
    "Rethrow": [("Rethrow", "28", "0A")] * 5,
    "SlotCopy": [("SlotCopy", "28", "0A")] * 5,
    "Unwind": [("Unwind", "28", "06"), ("CrossFrame", "28", "0A")] * 5,
}


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def capture(directory, name, args, env):
    result = subprocess.run(args, cwd=directory, env=env, capture_output=True, timeout=360)
    (directory / (name + ".out")).write_bytes(result.stdout)
    (directory / (name + ".err")).write_bytes(result.stderr)
    require(result.returncode == 0, f"see {name}.out and {name}.err")
    return result.stdout


def check_trace(path):
    calls = {name: [] for name in CALLS}
    for row in path.read_text(encoding="ascii").splitlines():
        caller, location, opcode, token, entry, method = row.split("\t")
        require(opcode in {"28", "6F"} and location.startswith("IL_"), row)
        require(method.startswith("06") and token.startswith(("06", "0A")), row)
        require(entry.startswith(OWNER) and caller.startswith(OWNER), row)
        calls[entry[len(OWNER):]].append((caller[len(OWNER):], opcode, token[:2]))
    for name, steps in CALLS.items():
        require(calls[name] == steps, (name, calls[name]))


def verify(args):
    output = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="isa-execution-"))
    if args.output:
        output.mkdir(parents=True)
    print("Execution evidence", output, flush=True)
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           {"PLATFORM", "LIB", "DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC"}}
    capture(output, "build", ["dotnet", "build", HERE / "IsaExecution.csproj",
                              "-c", "Release", "--artifacts-path", output, "-m:1",
                              "-p:NuGetAudit=false", "--nologo"], env)
    dll = output / "bin/IsaExecution/release/IsaExecution.dll"
    rows = capture(output, "reference", ["dotnet", "--fx-version", "10.0.14", dll],
                   dict(env, DOTNET_EnableHWIntrinsic="0")).decode("ascii").splitlines()
    require(len(rows) == len(CALLS), "missing reference entry")
    expected = []
    for line, key in zip(rows, sorted(CALLS)):
        owner, name, *values = line.split("\t")
        require(owner + "::" + name == OWNER + key and len(values) == len(INPUTS), line)
        require(all(-(1 << 31) <= int(v) < (1 << 31) for v in values), line)
        expected.append(f"PASS {OWNER}{name} {len(INPUTS)}")
    total = len(rows) * len(INPUTS)
    expected.append(f"NovaCLR priority methods={len(rows)} rows={total} exceptions=0")
    table = output / "reference.out"
    trace = output / "raw.tsv"
    native, plain = args.native.resolve(), args.plain.resolve()
    require(native != plain, "distinct hosts required")
    for label, command in (("plain", [plain, dll, table]), ("traced", [native, dll, table, trace])):
        require(capture(output, label, command, env).decode("ascii").splitlines() == expected, label)
    check_trace(trace)
    hashes = {name: hashlib.sha256(path.read_bytes()).hexdigest()
              for name, path in (("plain", plain), ("traced", native), ("dll", dll),
                                 ("cases", table), ("trace", trace))}
    result = {"entries": len(rows), "rows": total, "calls": sum(map(len, CALLS.values())), "sha256": hashes}
    report = json.dumps(result, indent=2, sort_keys=True) + "\n"
    (output / "summary.json").write_bytes(report.encode("ascii"))
    print(report)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("native", "plain"):
        parser.add_argument("--" + flag, required=True, type=Path)
    parser.add_argument("--output", type=Path)
    verify(parser.parse_args())
