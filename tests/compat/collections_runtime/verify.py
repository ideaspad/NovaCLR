"""Compare .NET 10 and NovaCLR dynamic collection operations. See README.txt."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import random
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SEED = 39073


def operations():
    # Every line observes the result, count, capacity, saved cursor and full order.
    fixed = """
        Lnew -1; Lnew 0; Lstart; Lnext; Lclear; Lnext; Lensure -1; Lcapacity -1
        Ladd 11; Ladd 22; Ladd 33; Ladd 44; Lstart; Lnext; Linsert -1 9; Lnext
        Lcapacity 2; Lnext; Lensure 5; Lnext; Lcapacity 4; Lnext; Lnext; Ladd 55; Lnext
        Lstart; Lnext; Lset 0 11; Lnext; Lnext; Lstart; Lremove 42; Lnext; Lremove 11; Lnext
        Lstart; Lget -1; Lget 4; Lset 4 7; Lerase 4; Linsert 5 7; Lnext; Lclear; Lnext
        Lnew 1; Ladd 8; Linsert 0 7; Linsert 2 7; Lindex 7; Lremove 7; Lindex 7; Lerase 0
        Lstart; Lnew -9; Lnext; Lclear; Lcapacity 0; Ladd -2147483648; Ladd 2147483647
        Lnew 11; Ladd 1; Ladd 2; Ladd 3; Ladd 4; Lstart; Lrange -1 -1; Lreverse -1 -1
        Lrange 9 -1; Lreverse 8 -1; Lrange 2147483647 2; Lreverse 1 2147483647; Lnext
        Lrange 4 0; Lnext; Ltrim; Lnext; Lreverse 4 0; Lnext; Lreverse 1 3; Lrange 1 2
        Lcapacity 3; Ltrim; Lstart; Lrange 0 2; Lnext; Ltrim
        Dnew -1; Dnew 0; Dstart; Dnext; Dclear; Dnext; Densure -1; Dget 1; Dlookup 1
        Dstart; Densure 1; Dnext; Dadd 0 4; Dadd 3 5; Dadd 6 6; Dstart; Dnext
        Dadd 3 -1; Dtryadd 3 -1; Dset 3 23; Dnext; Dremove 0; Dnext; Dnext; Dnext
        Dstart; Dremove 3; Densure 3; Dnext; Dadd 9 77; Dnext; Dadd 12 -12; Dadd 15 21
        Dstart; Dnext; Densure 23; Dnext; Dstart; Dnext; Dremove 9; Dremove 12; Dnext
        Densure 50; Dset -1 101; Dtryadd -2147483648 102; Dtryadd 2147483647 103
        Dlookup -1; Dlookup 0; Dget -2147483648; Dstart; Dnext; Dclear; Dnext; Dnext
        Dremove 9; Dadd 1 11; Dnext; Dstart; Dnew -1; Dnext; Dclear; Densure -1
        Dnew 3; Dadd 2 1; Dadd 5 2; Dadd 8 3; Dremove 5; Dget 2; Dget 8; Dadd 11 4
        Dstart; Dset 5 9; Dnext; Dstart; Dnext; Dset 2 44; Dnext; Dnext; Dnext; Dnext
        Densure 37; Dremove 5; Dremove 2; Dstart; Dnext; Dtrim 1; Dtrim 36; Dnext
        Dtrim 2; Dnext; Dadd 17 1; Dadd 20 2; Dstart; Dtrim 100; Dnext; Dclear; Dtrim 0
    """
    for line in fixed.splitlines():
        for fragment in line.split(";"):
            if fragment.strip():
                op, *args = fragment.split()
                yield (op, *map(int, args), *([0] * (2 - len(args))))
    yield "Dnew", 0, 0
    for capacity in range(1, 8420):
        yield "Densure", capacity, 0
    yield "Dnew", 0, 0
    yield "Lnew", 0, 0
    for n in range(100):
        yield "Ladd", n - 50, 0
        yield "Dadd", (n - 50) * 21, -n
    rng = random.Random(SEED)
    for _ in range(1800):
        op = rng.choice(("Ladd", "Linsert", "Lget", "Lset", "Lremove", "Lerase", "Lindex",
                         "Lensure", "Lcapacity", "Lstart", "Lnext", "Lnext", "Lclear", "Ltrim",
                         "Lrange", "Lreverse", "Dtrim",
                         "Dadd", "Dset", "Dtryadd", "Dlookup", "Dremove", "Dget", "Densure",
                         "Dstart", "Dnext", "Dnext", "Dclear"))
        x = rng.randrange(-3, 12)
        if op in ("Lcapacity", "Lensure", "Densure"):
            x = rng.randrange(-2, 100)
        y = rng.randrange(-2, 6) if op in ("Lrange", "Lreverse") else rng.randrange(-(2**31), 2**31)
        yield op, x, y


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def revision():
    try:
        return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True,
                                       stderr=subprocess.DEVNULL, timeout=30).strip()
    except (OSError, subprocess.SubprocessError):
        return None


def verify(native, work):
    print("TASK-039 output", work, flush=True)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_NOLOGO"] = "1"
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  timeout=30, text=True).strip()
    if not sdk.startswith("10.0."):
        raise ValueError("Requires .NET 10 SDK")
    native = Path(shutil.copy2(native, work / native.name))
    for name in ("Reference.csproj", "Reference.cs"):
        shutil.copyfile(HERE / name, work / name)
    subprocess.run(["dotnet", "build", "Reference.csproj", "-c", "Release",
                    "-p:NuGetAudit=false", "-v:q"], env=env, cwd=work, check=True, timeout=180)
    dll = work / "bin/Release/net10.0/Reference.dll"
    trace = work / "commands.txt"
    commands = [f"{op} {x} {y}" for op, x, y in operations()]
    trace.write_text("\n".join(commands) + "\n", encoding="utf-8", newline="\n")
    for name, cmd in (("reference", ["dotnet", dll]), ("native", [native])):
        with trace.open("rb") as source, (work / f"{name}.tsv").open("xb") as target, \
                (work / f"{name}.log").open("xb") as log:
            subprocess.run(cmd, stdin=source, stdout=target, stderr=log, env=env,
                           cwd=work, check=True, timeout=90)
    runtime = (work / "reference.log").read_text(encoding="utf-8").strip()
    if not runtime.startswith(".NET 10."):
        raise ValueError(f"Unexpected reference runtime {runtime}")
    reference = (work / "reference.tsv").read_text(encoding="utf-8").splitlines()
    actual = (work / "native.tsv").read_text(encoding="utf-8").splitlines()
    errors = Counter()
    counts = Counter()
    for row, (command, expected, observed) in enumerate(zip(commands, reference, actual, strict=True), 1):
        if expected != observed or len(expected.split("\t")) != 5:
            raise ValueError(f"row {row} {command}\n.NET {expected}\nNovaCLR {observed}")
        counts[command[0]] += 1
        result = expected.split("\t")[0]
        if result.startswith("System."):
            errors[result] += 1
    required = {"System.ArgumentOutOfRangeException/" + arg
                for arg in ("index", "count", "capacity", "value")}
    required.update(("System.ArgumentException/", "System.InvalidOperationException/",
                     "System.Collections.Generic.KeyNotFoundException/"))
    if set(counts) != {"L", "D"} or set(errors) != required:
        raise ValueError(f"Incomplete operation or exception coverage: {counts}, {errors}")
    inputs = [HERE / name for name in ("Reference.cs", "Reference.csproj",
                                       "collections_runtime.cpp", "verify.py")]
    inputs.extend(sorted((ROOT / "src/vm/collections/runtime").glob("containers.*")))
    evidence = {
        "executor": "NovaCLR internal VM collection component", "sdk": sdk, "reference": runtime,
        "git_head": revision(),
        "seed": SEED, "steps": len(commands), "operations": counts, "exceptions": errors,
        "sha256": {p.name: digest(p) for p in [trace, dll, native, work / "native.tsv",
                                              work / "reference.tsv", *inputs]},
    }
    (work / "summary.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print("TASK-039 matched", len(commands), "steps", dict(counts), dict(errors))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path, help="New output directory, otherwise a fresh temp directory")
    options = parser.parse_args()
    if options.out:
        folder = options.out.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="novaclr-containers-"))
    verify(options.native.resolve(strict=True), folder)
