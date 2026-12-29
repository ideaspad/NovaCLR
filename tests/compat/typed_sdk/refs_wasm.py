"""Verify public member-reference fixtures in Windows and Node."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess

from check_pair import check, require
from priority_wasm import INPUTS, build_clients
from supplemental_wasm import fixture_pin
from wasm import Toolchain, digest, run


ASSEMBLIES = {"SpanRefs": 54, "TupleRefs": 51, "ObjectRefs": 8, "NativeNull": 4,
              "ordinary": 1, "base": 1, "multi": 1}
ADDITIONAL = {"ValueRefs": 16, "TextRefs": 9, "MemoryRefs": 12}
DISPATCH = {"DynamicRefs": 26, "ExceptionRefs": 4, "AttributeRefs": 2}
BINDER = {"BinderRefs": 1}
SEARCH_METHODS = ("ContainsAny", "IndexOfAny")
SEARCH = {"SearchRefs": len(SEARCH_METHODS)}
CONTRACT = {"ContractRefs": 1}
# Controlled listener fixture only. Never execute the generator or the
# TriggerFailure fixture on a Microsoft runtime during this replay.
CONTRACT_FILES = {
    "ContractRefs.dll": "44784215ccc265f9025b5c88866d92d0d69fc196fcbc82ef317f28419b7972ef",
    "ContractRefs.tsv": "60d1884645d375d1a7440758b637874aae228eef27a4e260b4c86c3d68cdbd92",
}
DELEGATES = ("ordinary", "base", "multi")


def fixtures(args, assemblies):
    require("ContractRefs" not in assemblies or assemblies == CONTRACT, "run the contract fixture separately")
    paths = {}
    for stem in assemblies:
        delegate = stem in DELEGATES
        directory = args.delegates if delegate else getattr(args, stem.lower())
        paths[stem + ".dll"] = directory / (stem + ".dll")
        paths[stem + ".tsv"] = directory / (stem + ".tsv" if delegate else "cases.tsv")
    if assemblies == CONTRACT:
        require({k: digest(f) for k, f in paths.items()} == CONTRACT_FILES, "reviewed listener inputs")
    return paths


def expected(folder, stem):
    count = (ASSEMBLIES | ADDITIONAL | DISPATCH | BINDER | SEARCH | CONTRACT)[stem]
    entries = []
    for row in (folder / (stem + ".tsv")).read_text(encoding="ascii").splitlines():
        owner, method, *values = row.split("\t")
        if stem in DELEGATES:
            require((owner, method) == ("SlotCases", "Exercise"), "delegate entry")
        elif stem in SEARCH:
            require(owner == stem and len(entries) < count and method == SEARCH_METHODS[len(entries)],
                    "writable search entry or order")
        elif stem in BINDER:
            require((owner, method) == (stem, "BindConvert"), "binder entry")
        elif stem in CONTRACT:
            require((owner, method) == ("ContractCases", "ListenerFailure") and
                    values == [str(x ^ (17 if x <= 0 else 31)) for x in INPUTS], "contract listener entry")
        else:
            require(owner == stem and method.isidentifier(), "owner or method")
        require(len(values) == len(INPUTS) and all(-(2**31) <= int(x) < 2**31 for x in values),
                "i32 reference range")
        entries.append(f"PASS {owner}::{method} {len(INPUTS)}")
    require(len(entries) == len(set(entries)) == count, "missing or repeated rows")
    return entries + [f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0"]


def exception_reference(out, env):
    """Independent .NET reference for the separator before an integer unmatched value."""
    folder = out / "message-reference"
    folder.mkdir()
    (folder / "Message.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
        '<OutputType>Exe</OutputType></PropertyGroup></Project>', encoding="ascii")
    (folder / "Program.cs").write_text(r"""
using System;
using System.Globalization;
using System.Runtime.CompilerServices;
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
foreach (int x in new int[] {0, 1, -1, int.MinValue, int.MaxValue})
{
    var message = new SwitchExpressionException((object)x).Message;
    string lf = message.Replace("\r\n", "\n");
    if (lf.Split('\n').Length != 2 || lf.Contains('\r')) throw new Exception(message);
    Console.WriteLine($"{x}\t{message.Length}\t{lf.Length}");
}
""", encoding="ascii")
    managed_env = {k: v for k, v in env.items() if k.upper() not in {"PLATFORM", "LIB"}}
    run(folder, managed_env, "dotnet", "build", "Message.csproj", "-m:1", "-c", "Release",
        "--nologo", "-p:NuGetAudit=false")
    raw = run(folder, managed_env, "dotnet", "--fx-version", "10.0.14", "bin/Release/net10.0/Message.dll")
    (folder / "lengths.tsv").write_bytes(raw)
    original, explicit, errors = [], [], []
    for x, row in zip(INPUTS, raw.decode().splitlines(), strict=True):
        value, crlf, lf = map(int, row.split("\t"))
        require(value == x and lf + 1 == crlf, "exception message reference")
        original.append(str(crlf))
        explicit.append(str(lf))
        errors.append(f"ExceptionRefs::SwitchMessage input={x} expected={crlf} actual={lf} status=0")
    rows = (out / "ExceptionRefs.tsv").read_text(encoding="ascii").splitlines()
    prefix = ["ExceptionRefs", "SwitchMessage"]
    pos, = [i for i, row in enumerate(rows) if row.split("\t")[:2] == prefix]
    require(rows[pos].split("\t")[2:] == original, "SwitchMessage length mismatch")
    rows[pos] = "\t".join(prefix + explicit)
    (out / "ExceptionRefs-lf.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return errors


def compare(tools, install, wasm, pin, sources, input_pin, out, assemblies):
    check(wasm, install, pin)
    require(fixture_pin(sources) == input_pin, "trusted reference inputs")
    out.mkdir(parents=True)
    for name, source in sources.items():
        shutil.copyfile(source, out / name)
    require(fixture_pin({name: out / name for name in sources}) == input_pin, "copied reference inputs")
    if "ContractRefs" in assemblies:
        require(assemblies == CONTRACT and {n: digest(out / n) for n in sources} == CONTRACT_FILES,
                "isolated listener fixture")
    require(len({digest(out / (name + ".dll")) for name in assemblies}) == len(assemblies),
            "duplicate assemblies")
    expected_lines = {name: expected(out, name) for name in assemblies}
    inputs = list(sources)
    differences = []
    if "ExceptionRefs" in assemblies:
        differences = exception_reference(out, tools.env)
        inputs.append("ExceptionRefs-lf.tsv")
    hashes = build_clients(tools, install, wasm, out, inputs)
    if differences:
        for name in ("Program.cs", "Message.csproj", "lengths.tsv", "bin/Release/net10.0/Message.dll"):
            path = "message-reference/" + name
            hashes[path] = digest(out / path)
    for name in ("client.exe", "client.js", "client.wasm"):
        hashes[name] = digest(out / name)
    for stem, lines in expected_lines.items():
        for backend, command in (("windows", [out / "client.exe"]), ("node", [tools.node, "client.js"])):
            table = stem + ".tsv"
            if stem == "ExceptionRefs" and backend == "node":
                raw = subprocess.run([*command, stem + ".dll", table], cwd=out, env=tools.env,
                                     capture_output=True, timeout=240)
                for suffix, data in (("txt", raw.stdout), ("err", raw.stderr)):
                    name = f"ExceptionRefs-node-raw.{suffix}"
                    (out / name).write_bytes(data)
                    hashes[name] = digest(out / name)
                raw_lines = [s for s in lines if s != "PASS ExceptionRefs::SwitchMessage 5"]
                require(raw.returncode == 1 and raw.stdout.decode().splitlines() == raw_lines and
                        raw.stderr.decode().splitlines() == differences, "raw exception differences")
                table = "ExceptionRefs-lf.tsv"
            proc = subprocess.run([*command, stem + ".dll", table], cwd=out, env=tools.env,
                                  capture_output=True, timeout=240)
            trace = out / f"{stem}-{backend}.txt"
            trace.write_bytes(proc.stdout)
            hashes[trace.name] = digest(trace)
            require(proc.returncode == 0 and not proc.stderr and proc.stdout.decode().splitlines() == lines,
                    f"{backend} {stem}: {proc.stderr!r}")
        print(stem, "matched", assemblies[stem] * len(INPUTS), flush=True)
    check(wasm, install, pin)
    require(fixture_pin(sources) == input_pin and all(digest(out / k) == v for k, v in hashes.items()),
            "changed reference artifacts")
    report = {"paired_summary_sha256": pin, "inputs_sha256": input_pin, "sha256": hashes,
              "methods_per_assembly": assemblies, "rows": sum(assemblies.values()) * len(INPUTS)}
    if differences:
        report["wasm_vs_windows_differences"] = differences
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    basic = ("spanrefs", "tuplerefs", "objectrefs", "nativenull", "delegates")
    extra = ("valuerefs", "textrefs", "memoryrefs")
    dispatch = ("dynamicrefs", "exceptionrefs", "attributerefs")
    for key in (*basic, *extra, *dispatch, "binderrefs", "searchrefs", "contractrefs"):
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--print-pin", action="store_true", help="Only fingerprint trusted input files")
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--inputs-sha256")
    args = parser.parse_args()
    assemblies = {}
    for group, matrix in ((basic, ASSEMBLIES), (extra, ADDITIONAL), (dispatch, DISPATCH),
                          (("binderrefs",), BINDER), (("searchrefs",), SEARCH), (("contractrefs",), CONTRACT)):
        supplied = [getattr(args, key) for key in group]
        if any(supplied):
            if not all(supplied):
                parser.error("provide the full group: " + " ".join("--" + key for key in group))
            assemblies.update(matrix)
    if not assemblies:
        parser.error("at least one complete group of fixtures is required")
    sources = fixtures(args, assemblies)
    if args.print_pin:
        print(fixture_pin(sources))
    elif not all((args.install, args.wasm, args.packs, args.out, args.sha256, args.inputs_sha256)):
        parser.error("provide --install, --wasm, --packs, --out, --sha256 and --inputs-sha256")
    else:
        compare(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
                args.sha256.lower(), sources, args.inputs_sha256.lower(), args.out.resolve(), assemblies)
