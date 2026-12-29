"""Reproduce direct ISA calls from the 10.0.14 missing-member ledger.

This diagnostic never writes to coverage or treats a rejected call as a managed
exception. The reference runner checks every owner before running any probe.
"""
import argparse
import collections
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


MEMBERS = "f3900aee9517f4a427f365c3626d26e1f9751401a3d22c6a3694e96a4ccf25fb"
ISA = "System.Runtime.Intrinsics."
INPUTS = [0, 1, -1, -2147483648, 2147483647]
PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <EnableNETAnalyzers>false</EnableNETAnalyzers>
    <DebugType>none</DebugType>
    <PathMap>$(MSBuildProjectDirectory)=/_/isa</PathMap>
  </PropertyGroup>
</Project>
"""
RUN = """
if (Environment.Version.ToString() != "10.0.14" ||
    Environment.GetEnvironmentVariable("DOTNET_EnableHWIntrinsic") != "0")
    throw new InvalidOperationException("Expected the 10.0.14 software reference");
foreach (var method in typeof(IsaCases).GetMethods(BindingFlags.Public | BindingFlags.Static)
                                     .OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    var results = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(x => probe(x));
    Console.WriteLine($"IsaCases\\t{method.Name}\\t{string.Join("\\t", results)}");
}
"""


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def arguments(signature):
    match = re.fullmatch(r"cc=00 arity=0 required=(\d+) \((.*)\)->(.+)", signature)
    require(match, signature)
    types = []
    s = match[2]
    start = depth = 0
    for i, char in enumerate(s + ","):
        if char == "<":
            depth += 1
        elif char == ">":
            depth -= 1
            require(depth >= 0, signature)
        elif char == "," and not depth and s:
            name = re.sub(r"valuetype \[[\w.]+\]", "", s[start:i])
            name = re.sub(r"\x60\d+", "", name)
            require(re.fullmatch(r"[\w.,<>]+", name), name)
            types.append("default(" + name + ")")
            start = i + 1
    require(depth == 0 and int(match[1]) == len(types), signature)
    return ", ".join(types)


def select(path):
    # Only this archived, verified worklist can be translated into C#.
    require(digest(path) == MEMBERS, "Expected the original .25 members.csv")
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["kind"] != "method" or not row["type"].startswith(
                    tuple(ISA + family + "." for family in ("X86", "Arm", "Wasm"))):
                continue
            if "*" in row["signature"] or "&" in row["signature"]:
                continue
            require(row["scope"] == "public" and row["task"] == "TASK-034", row)
            require(re.fullmatch(r"[\w.+]+", row["type"]) and row["name"].isalnum(), row)
            yield row


def emit(directory, rows):
    owners = sorted({row["type"].replace("+", ".") for row in rows})
    # The pinned inventory includes experimental APIs and obsolete overloads.
    lines = ["#pragma warning disable SYSLIB5003, SYSLIB5004, SYSLIB0055",
             "using System;", "using System.Linq;", "using System.Reflection;"]
    lines += [f'if ({name}.IsSupported) throw new InvalidOperationException("{name}");'
              for name in owners]
    lines += [RUN, "public static class IsaCases", "{"]
    for i, row in enumerate(rows):
        name = row["type"].replace("+", ".") + "." + row["name"]
        call = f'{name}({arguments(row["signature"])})'
        lines += [f"    public static int M{i:04d}(int x)", "    {",
                  "        try { " + call + "; return x; }",
                  "        catch (PlatformNotSupportedException) { return ~x; }", "    }"]
    lines += ["}", ""]
    (directory / "Program.cs").write_bytes("\n".join(lines).encode("ascii"))
    (directory / "Isa.csproj").write_bytes(PROJECT.encode("ascii"))


def execute(directory, label, command, env):
    proc = subprocess.run(command, cwd=directory, capture_output=True, timeout=900, env=env)
    for suffix, value in ((".out", proc.stdout), (".err", proc.stderr)):
        (directory / (label + suffix)).write_bytes(value)
    return proc


def verify_calls(directory, image, rows, env):
    import shutil

    root = Path(__file__).resolve().parents[4]
    family = directory / "family"
    family.mkdir()
    for source in ("tools/compat/coverage/Calls.cs", "tools/compat/surface/Signatures.cs",
                   "tools/compat/surface/Surface.csproj", "tests/compat/coverage/FamilyCases.cs"):
        shutil.copyfile(root / source, family / Path(source).name)
    build = execute(directory, "inspector", ["dotnet", "build", family / "Surface.csproj",
                                             "-o", family / "bin", "-c", "Release", "-m:1",
                                             "-p:NuGetAudit=false", "--nologo"], env)
    require(build.returncode == 0, "inspector.out")
    target = directory / "priority" / image.name
    target.parent.mkdir()
    shutil.copyfile(image, target)
    ref = execute(directory, "calls", ["dotnet", "--fx-version", "10.0.14",
                                       family / "bin/Surface.dll", target], env)
    require(ref.returncode == 0, "calls.err")
    indexed = {}
    entries = set()
    for line in ref.stdout.splitlines():
        record = json.loads(line)
        if record["suite"] != "priority" or not record["caller"].startswith("IsaCases::"):
            continue
        name = record["caller"].split("::")[1]
        if record.get("entry"):
            require(name not in entries, name)
            entries.add(name)
            continue
        require(name not in indexed and record["op"] == "28" and record["flags"] == 0, name)
        indexed[name] = record
    require(entries == set(indexed) == {f"M{i:04d}" for i in range(len(rows))}, "entry set")
    for i, row in enumerate(rows):
        site = indexed[f"M{i:04d}"]
        require(site["identity"] == row["assembly_identity"] and all(
            site[field] == row[field] for field in ("type", "name", "signature")), site)
        row["method_token"] = site["method"]
        row["site"] = site["site"]
        row["member_ref"] = site["token"]
    require(len({row["member_ref"] for row in rows}) == len(rows), "duplicate overload")


def diagnose(directory, rows):
    patterns = {b"unsupported method, sections or locals": "body",
                b"unbound external method": "binding"}
    for host in ("plain", "traced"):
        failures = collections.defaultdict(list)
        data = (directory / (host + ".err")).read_bytes()
        for line in data.splitlines():
            if not line.startswith(b"  invoke: "):
                continue
            match = re.fullmatch(rb"  invoke: 0x(\w+) (IL_\w+): (.*?) \[Isa.dll!IsaCases\.(M\d+)\]", line)
            if match:
                method, site, reason, probe = match.groups()
                failures[probe.decode()].append((method.decode(), site.decode(),
                                                 patterns.get(reason, "other")))
        for row in rows:
            records = failures.get(row["probe"], [])
            same = len(records) == len(INPUTS) and len(set(records)) == 1
            if same:
                method, site, stage = records[0]
                require(method.upper() == row["method_token"].upper(), row["probe"])
                row[host + "_il"] = site
                row[host + "_stage"] = stage
            else:
                row[host + "_il"] = ""
                row[host + "_stage"] = "matched" if row[host] == "matched" else "inspect"


def collect(args):
    directory = args.output.resolve()
    rows = list(select(args.members))
    require(len(rows) == 7259, len(rows))
    directory.mkdir(parents=True)
    emit(directory, rows)
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           {"PLATFORM", "LIB", "COMPLUS_ENABLEHWINTRINSIC", "DOTNET_ENABLEHWINTRINSIC"}}
    build = execute(directory, "build", ["dotnet", "build", "Isa.csproj", "-c", "Release",
                                         "-m:1", "-p:NuGetAudit=false", "--nologo"], env)
    require(build.returncode == 0, "build.out")
    image = directory / "bin/Release/net10.0/Isa.dll"
    verify_calls(directory, image, rows, env)
    ref = execute(directory, "reference", ["dotnet", "--fx-version", "10.0.14", image],
                  dict(env, DOTNET_EnableHWIntrinsic="0"))
    require(ref.returncode == 0, "reference.err")
    cases = directory / "reference.out"
    table = ref.stdout.decode("ascii").splitlines()
    require(len(table) == len(rows), "missing reference rows")
    for i, line in enumerate(table):
        owner, name, *values = line.split("\t")
        require((owner, name) == ("IsaCases", f"M{i:04d}"), line)
        values = list(map(int, values))
        require(values in (INPUTS, [~x for x in INPUTS]), line)
        rows[i]["probe"] = name
        rows[i]["reference"] = "return" if values == INPUTS else "PlatformNotSupportedException"
    summary = {"members": MEMBERS, "dll": digest(image), "cases": digest(cases),
               "reference": dict(collections.Counter(row["reference"] for row in rows)),
               "methods": len(rows), "inputs": len(rows) * len(INPUTS), "hosts": {}}
    for label, host in (("plain", args.plain.resolve()), ("traced", args.native.resolve())):
        extra = [directory / "trace.tsv"] if label == "traced" else []
        run = execute(directory, label, [host, image, cases, *extra], env)
        require(run.returncode in (0, 1), label)
        passed = re.findall(rb"^PASS IsaCases::(M\d+) 5\r?$", run.stdout, re.M)
        require(len(set(passed)) == len(passed), "duplicate result")
        passed = {name.decode("ascii") for name in passed}
        require(passed <= {row["probe"] for row in rows}, "unknown result")
        require((run.returncode == 0) == (len(passed) == len(rows)), label)
        require(f"NovaCLR priority methods={len(rows)} ".encode() in run.stdout, "incomplete replay")
        for row in rows:
            row[label] = "matched" if row["probe"] in passed else "unmatched"
        summary["hosts"][label] = {"sha256": digest(host), "matched": len(passed),
                                   "unmatched": len(rows) - len(passed), "exit": run.returncode,
                                   "status_5": len(re.findall(rb" status=5\r?$", run.stderr, re.M))}
    diagnose(directory, rows)
    for name, result in summary["hosts"].items():
        result["stages"] = dict(collections.Counter(row[name + "_stage"] for row in rows))
    with (directory / "results.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    report = json.dumps(summary, indent=2, sort_keys=True) + "\n"
    (directory / "summary.json").write_bytes(report.encode("ascii"))
    print(report)
    return 1 if any(host["unmatched"] for host in summary["hosts"].values()) else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("members", "output", "plain", "native"):
        parser.add_argument("--" + arg, required=True, type=Path)
    raise SystemExit(collect(parser.parse_args()))
