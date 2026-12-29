"""Replay the private .NET 10 Int32 Sum vector loop on Windows x64 AVX2.

Run from the source root in x64 Developer PowerShell with --build DIR
(containing Release novaclr.lib), --runtime FX and --out NEW. This is
an isolated diagnostic, never a replacement for the public Sum gate.
"""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files
from short_sum import generate as short_reference


HERE = Path(__file__).resolve().parent
LENGTHS = {32, 33, 39, 40, 41, 56, 63, 64, 65, 96, 97, 129, 256}
SITES = {0: 229, 0x11B: 273, 0x1A9: 30, 0x1CB: 26, 0x1F8: 118}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def reference(out, software):
    mode = "software" if software else "default"
    env = os.environ.copy()
    if software:
        env["DOTNET_EnableHWIntrinsic"] = "0"
    dll = out / "oracle/bin/Release/net10.0/Oracle.dll"
    run = subprocess.run(["dotnet", "exec", "--fx-version", PATCH, dll],
                         capture_output=True, text=True, env=env, check=True)
    (out / f"{mode}.tsv").write_text(run.stdout, encoding="utf-8")
    banner = f"Runtime={PATCH} Accelerated={not software} Width={4 if software else 8}"
    header, linq, core = run.stderr.splitlines()
    require(header == banner, run.stderr)
    loaded = [Path(linq), Path(core)]
    require([p.name for p in loaded] == ["System.Linq.dll", "System.Private.CoreLib.dll"], run.stderr)
    require(loaded[0].parent == loaded[1].parent, run.stderr)
    check_files(loaded[0].parent, IMAGES)
    (out / f"{mode}.txt").write_text(run.stderr, encoding="utf-8")
    rows = {}
    for line in run.stdout.splitlines():
        name, status, value, data = line.split("\t")
        require(name and name not in rows, f"duplicate {name}")
        require(status == "ok" or (status, value) == ("overflow", "-2146233066"), line)
        rows[name] = (tuple(map(int, data.split(","))), status, int(value))
    require(len(rows) == 676 and {len(row[0]) for row in rows.values()} == LENGTHS, mode)
    return rows


def check_enumeration(out, cmd, payload, total):
    # A custom IEnumerable on the reference side rules out both span fast paths.
    project = out / "enumerator"
    project.mkdir()
    shutil.copyfile(HERE / "SumEnumerator.cs", project / "SumEnumerator.cs")
    csproj = project / "EnumOracle.csproj"
    csproj.write_text("""<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>
    <OutputType>Exe</OutputType><TargetFramework>net10.0</TargetFramework>
    <DefineConstants>SUM_ENUMERATOR</DefineConstants>
    </PropertyGroup></Project>""", encoding="utf-8")
    subprocess.run(["dotnet", "build", csproj, "-c", "Release", "--nologo", "-p:NuGetAudit=false"],
                   check=True)
    dll = project / "bin/Release/net10.0/EnumOracle.dll"
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", PATCH, dll], input=payload,
                            text=True, capture_output=True, check=True)
    require([Path(p).resolve() for p in oracle.stderr.splitlines()] ==
            [p.resolve() for p in cmd[1:]], "wrong enumerator runtime")
    actual = subprocess.run([*cmd, "enumerate"], input=payload, text=True, capture_output=True, check=True)
    counts = Counter()
    for label, data in [("oracle", oracle.stdout), ("actual", actual.stdout)]:
        (out / f"enumerate-{label}.tsv").write_text(data, encoding="utf-8")
    for i, (line, want, source) in enumerate(zip(actual.stdout.splitlines(), oracle.stdout.splitlines(),
                                                payload.splitlines(), strict=True)):
        require(line == want, f"enumeration row {i} expected {want!r}, got {line!r}")
        status, value, opens, moves, reads, disposals = line.split("\t")
        require(opens == disposals == "1", f"enumerator lifetime {i}")
        length = int(source.split()[0])
        if status == "ok":
            require(int(moves) == length + 1 and int(reads) == length, f"incomplete enumeration {i}")
        else:
            require(status == "overflow" and value == "-" and 0 < int(moves) == int(reads) <= length,
                    f"invalid unwind {i}")
        counts[status] += 1
    require(counts.total() == total and counts["ok"] and counts["overflow"], "missing enumeration paths")
    print("enumerator", dict(counts), "disposed", total)


def replay(out, cmd, rows, soft):
    # The executable sees only the input lengths and values, never the oracle.
    payload = "".join(f"{len(data)} {' '.join(map(str, data))}\n" for data, _, _ in rows.values())
    run = subprocess.run(cmd, input=payload, text=True, stdout=subprocess.PIPE, check=True)
    (out / "vector.tsv").write_text(run.stdout, encoding="utf-8")
    sites = Counter()
    for (name, (data, want, value)), line in zip(rows.items(), run.stdout.splitlines(), strict=True):
        status, actual, site, loads = line.split("\t")
        site, loads = int(site), int(loads)
        require(status == want and actual == (str(value) if want == "ok" else "-"), f"{name} {line}")
        require((site == 0) == (status == "ok") and site in SITES, f"{name} {line}")
        require(4 <= loads <= len(data) // 8, f"{name} {line}")
        if site in (0, 0x1CB, 0x1F8):
            require(loads == max(4, (len(data) - 1) // 8), f"{name} {line}")
        sites[site] += 1
    require(sites == SITES, str(sites))
    small = short_reference(out)
    require({len(row[0]) for row in small.values()} == set(range(32)), "missing short lengths")
    short = "".join(f"{len(data)} {' '.join(map(str, data))}\n" for data, _, _ in small.values())

    def scalar_output(cases):
        # The pinned constrained addition begins at IL_00D6, before the call opcode.
        return "".join(f"ok\t{value}\t0\t0\n" if status == "ok" else "overflow\t-\t214\t0\n"
                       for _, status, value in cases.values())

    prefix = scalar_output(small)
    total = len(small) + len(rows)
    for mode, modes, expected in [
        ("accelerated", ("span", "array", "list"), prefix + run.stdout),
        ("software", ("portable", "array-soft", "list-soft"), prefix + scalar_output(soft)),
        ("fallback", ("other",), "enumerator\t-\t27\t0\n" * total),
    ]:
        for source in modes:
            outer = subprocess.run([*cmd, source], input=short + payload, text=True,
                                   stdout=subprocess.PIPE, check=True)
            (out / f"path-{source}.tsv").write_text(outer.stdout, encoding="utf-8")
            for i, (actual, want) in enumerate(zip(outer.stdout.splitlines(), expected.splitlines(), strict=True)):
                require(actual == want, f"{source} row {i} expected {want!r}, got {actual!r}")
        print(mode, modes, total, "rows each")
    check_enumeration(out, cmd, short + payload, total)
    for args, payload, error in [
        (cmd, "31\n", "invalid vector input size"),
        (cmd, "32 1\n", "truncated input"),
        (cmd, "", "missing or invalid input"),
        (cmd[:1] + cmd[:0:-1], "", "unrecognized implementation image"),
        ([cmd[0], out / "missing.dll", cmd[2]], "", "missing input"),
    ]:
        test = subprocess.run(args, input=payload, text=True, capture_output=True)
        require(test.returncode == 1 and not test.stdout and test.stderr.strip() == error, repr(test))
    partial = "32 " + "1 " * 32 + "\n4294967296"
    test = subprocess.run(cmd, input=partial, text=True, capture_output=True)
    require(test.returncode == 1 and test.stdout == "ok\t32\t0\t4\n" and
            test.stderr.strip() == "invalid length", repr(test))
    print(f"private vector loop only: {sum(sites.values())} matched, sites {dict(sites)}, negatives 6")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("runtime", "build", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    check_files(args.runtime, IMAGES)
    require(subprocess.check_output(["dotnet", "--version"], text=True).strip() == SDK, SDK)
    oracle = out / "oracle"
    oracle.mkdir()
    shutil.copyfile(HERE / "VectorOracle.cs", oracle / "VectorOracle.cs")
    project = oracle / "Oracle.csproj"
    project.write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <DefineConstants>VECTOR_ORACLE</DefineConstants>
  </PropertyGroup>
</Project>
""", encoding="utf-8")
    subprocess.run(["dotnet", "build", project, "-c", "Release", "--nologo", "-p:NuGetAudit=false"],
                   check=True)
    rows = reference(out, False)
    soft = reference(out, True)
    require(list(rows) == list(soft) and all(rows[k][0] == soft[k][0] for k in rows), "input drift")
    delta = [rows[k] != soft[k] for k in rows]
    require(sum(delta) == 251 and sum(delta[:10]) == 3, "missing hardware divergence")
    exe = out / "vector.exe"
    lib = args.build / "novaclr.lib"
    subprocess.run(["cl", "/nologo", "/std:c++17", "/MD", "/utf-8", "/O2", "/W4", "/WX",
                    "/EHsc", "/Isrc", "/Idocs/contracts", "/arch:AVX2", f"/Fo{out / 'vector.obj'}",
                    f"/Fe{exe}", HERE / "vector_il.cpp", lib], check=True)
    replay(out, [exe, args.runtime / "System.Linq.dll", args.runtime / "System.Private.CoreLib.dll"], rows, soft)
    with (out / "sha256.txt").open("w", encoding="utf-8") as report:
        for path in [exe, lib, *sorted(out.glob("*.tsv"))]:
            with path.open("rb") as source:
                print(hashlib.file_digest(source, "sha256").hexdigest(), path.name, file=report)


if __name__ == "__main__":
    main()
