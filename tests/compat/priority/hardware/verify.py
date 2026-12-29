"""Check scalar capability queries against the .NET interpreter-style software fallback."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = [0, 1, -1, -2147483648, 2147483647]


def require(condition, name):
    if not condition:
        raise ValueError(name)


def capture(out, name, cmd, env):
    result = subprocess.run(cmd, cwd=out, env=env, capture_output=True, timeout=300)
    (out / (name + ".out")).write_bytes(result.stdout)
    (out / (name + ".err")).write_bytes(result.stderr)
    require(result.returncode == 0, name)
    return result.stdout.decode().splitlines()


def reject_unknown(out, dll, hosts, raw):
    binary = dll.read_bytes()
    mutations = [("Arm0", b"AdvSimd"), ("Arm0", b"Arm64"),
                 ("Arm0", b"System.Runtime.Intrinsics"), ("Vector128Shape", b"Vector128`1")]
    for i, (method, name) in enumerate(mutations):
        old = name + b"\0"
        require(binary.count(old) == 1, str(name))
        image = out / f"reject{i}.dll"
        image.write_bytes(binary.replace(old, b"Z" + old[1:]))
        row = next(line for line in raw if line.split("\t")[1] == method)
        table = out / f"reject{i}.tsv"
        trace = out / f"reject{i}.trace"
        table.write_bytes((row + "\n").encode("ascii"))
        for j, host in enumerate(hosts):
            args = [host, image, table, *([trace] if not j else [])]
            result = subprocess.run(args, cwd=out, capture_output=True, timeout=60)
            (out / f"reject{i}-host{j}.err").write_bytes(result.stderr)
            require(result.returncode == 1 and result.stderr.count(b" status=5") == 5, str(name))
            require(b"PASS " not in result.stdout and trace.read_bytes() == b"", "unexpected execution")


def verify(args):
    out = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="hardware-"))
    if args.output:
        out.mkdir(parents=True)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    capture(out, "build", ["dotnet", "build", HERE / "Probe.csproj", "-c", "Release",
                           "--artifacts-path", out, "-p:NuGetAudit=false", "-m:1", "--nologo"], env)
    dll = out / "bin/Probe/release/Probe.dll"
    oracle = ["dotnet", "--fx-version", "10.0.14", dll]
    capture(out, "default", oracle, env)
    raw = capture(out, "portable", oracle, dict(env, DOTNET_EnableHWIntrinsic="0"))
    expected = []
    for line in raw:
        cls, method, *values = line.split("\t")
        require(cls == "Hardware23Cases" and len(values) == 5, line)
        width = int(method[6:-5]) if method.startswith("Vector") else 0
        # Twelve numeric element types each occupy one full vector in this test.
        require(list(map(int, values)) == [x ^ (12 * (width // 8)) for x in INPUTS], line)
        expected.append(f"PASS {cls}::{method} 5")
    require(len(set(expected)) == len(raw) == 18, "incomplete feature groups")
    table = out / "cases.tsv"
    table.write_bytes(("\n".join(raw) + "\n").encode("ascii"))
    expected.append(f"NovaCLR priority methods={len(raw)} rows={len(raw)*5} exceptions=0")
    if not args.native or not args.plain:
        require(not args.native and not args.plain, "both hosts required")
        return
    trace = out / "raw.tsv"
    hosts = [args.native.resolve(), args.plain.resolve()]
    for i, exe in enumerate(hosts):
        result = capture(out, f"host{i}", [exe, dll, table, *([trace] if not i else [])], env)
        require(result == expected, str(exe))
    sites = [line.split("\t") for line in trace.read_text(encoding="ascii").splitlines()]
    require(len(sites) == 5 * (95 + 4 * (12 * 2 + 2 + 1 + 2)), "probe trace count")
    require(all(row[2] == "28" for row in sites), "unexpected opcode")
    reject_unknown(out, dll, hosts, raw)
    hashes = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in [*hosts, dll, table, trace]}
    print(json.dumps(dict(entries=len(raw), rows=len(raw) * 5, calls=len(sites), rejected_per_host=20, sha256=hashes)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("native", "plain", "output"):
        parser.add_argument("--" + flag, type=Path)
    verify(parser.parse_args())
