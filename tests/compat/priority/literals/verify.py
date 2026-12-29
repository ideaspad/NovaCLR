"""Check compiler-inlined .NET 10.0.14 literal values independently of the call index."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SURFACE = "e8a786b9add916963a72f2b0f0d3c169633fec4fb810aa5e4d65f17d64c88071"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def framework(runtime):
    if runtime is None:
        runtime = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App/10.0.14"
    manifest = HERE.parents[3] / "docs/evidence/bcl-phase3/inputs.sha256"
    locked = {name: sha for sha, name in (line.split("  ", 1) for line in manifest.read_text().splitlines())}
    images = [runtime.resolve() / name for name in ("System.Runtime.dll", "System.Private.CoreLib.dll")]
    for image in images:
        if digest(image) != locked["runtime/" + image.name]:
            raise ValueError(f"expected the pinned 10.0.14 {image.name}")
    return images


def inputs(surface):
    # This file supplies C# identifiers. Validate the exact trusted input before generation.
    raw = surface.read_bytes()
    if hashlib.sha256(raw).hexdigest() != SURFACE:
        raise ValueError("expected the pinned 10.0.14 surface.jsonl")
    for line in raw.splitlines():
        item = json.loads(line)
        # FieldAttributes.Public | FieldAttributes.Literal, ignoring unrelated flags.
        if item["kind"] == "field" and (item["flags"] & 0x47) == 0x46:
            yield item


def generate(out, rows):
    project = (HERE / "Oracle.csproj").read_text(encoding="utf8")
    (out / "Inline.csproj").write_text(project.replace("Exe</OutputType>", "Library</OutputType>"),
                                        encoding="utf8")
    with (out / "fields.tsv").open("x", encoding="utf8", newline="\n") as fields, \
            (out / "Inline.cs").open("x", encoding="utf8", newline="\n") as src:
        print("public static class InlineCases {", file=src)
        for i, row in enumerate(rows):
            method = f"F{i:05d}"
            print(method, row["assembly"], row["type"], row["name"], sep="\t", file=fields)
            owner = row["type"].replace("+", ".").replace(".", ".@")
            value = f'global::@{owner}.@{row["name"]}'
            print(f"public static int {method}(int x) {{ unchecked {{", file=src)
            if row["signature"] == "String":
                print(f"string? s = {value}; if (s is null) return ~x; for(int i=0;i<s.Length;i++) x=x*31+s[i]; return x;", file=src)
            elif row["signature"] == "Single":
                print(f"return global::System.BitConverter.SingleToInt32Bits({value}) ^ x;", file=src)
            else:
                if row["signature"] == "Double":
                    value = f"global::System.BitConverter.DoubleToUInt64Bits({value})"
                print(f"return (int)(x==0 ? (ulong){value} : (ulong){value} >> 32) ^ x;", file=src)
            print("} }", file=src)
        print("}", file=src)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("surface", "native", "plain", "output"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--runtime", type=Path, help="directory containing the two .NET 10.0.14 implementation DLLs")
    args = parser.parse_args()
    dependencies = framework(args.runtime)
    rows = list(inputs(args.surface / "surface.jsonl"))
    if len(rows) != 5577:
        raise ValueError("incomplete surface")
    out = args.output.resolve()
    out.mkdir(parents=True)
    generate(out, rows)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}

    def run(label, *cmd):
        path = out / (label + ".log")
        with path.open("xb") as log:
            res = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=out, env=env, timeout=900)
        if res.returncode:
            raise RuntimeError(f"{label} exit {res.returncode}, see {path}")
        return path.read_text(encoding="utf8").splitlines()

    for name, folder in (("Inline", out), ("Oracle", HERE)):
        run(name, "dotnet", "build", folder / (name + ".csproj"), "--artifacts-path", out / "build",
            "-c", "Release", "-m:1", "-p:NuGetAudit=false", "--nologo")
    lib = out / "build/bin/Inline/release/Inline.dll"
    oracle = out / "build/bin/Oracle/release/Oracle.dll"
    (out / "Inline.dll").write_bytes(lib.read_bytes())
    if run("reference", "dotnet", "--fx-version", "10.0.14", oracle,
           "Inline.dll", "fields.tsv") != [f"10.0.14 {len(rows)}"]:
        raise ValueError("reference count")
    case_rows = (out / "cases.tsv").read_text(encoding="utf8").splitlines()
    if len(case_rows) != len(rows):
        raise ValueError("incomplete reference")
    for i, line in enumerate(case_rows):
        cells = line.split("\t")
        if len(cells) != 7 or cells[:2] != ["InlineCases", f"F{i:05d}"] or any(
                not -(1 << 31) <= int(item) < (1 << 31) for item in cells[2:]):
            raise ValueError(f"unexpected reference line {i+1}")
    check = [f"PASS InlineCases::F{i:05d} 5" for i in range(len(rows))]
    check.append(f"NovaCLR priority methods={len(rows)} rows={5*len(rows)} exceptions=0")
    hosts = {"native": args.native.resolve(strict=True), "plain": args.plain.resolve(strict=True)}
    if digest(hosts["native"]) == digest(hosts["plain"]):
        raise ValueError("distinct tracing and plain hosts required")
    # Double literals use the managed BitConverter.DoubleToUInt64Bits wrapper.
    loads = [part for image in dependencies for part in ("--load", image)]
    for label, host in hosts.items():
        if run(label, host, *loads, "Inline.dll", "cases.tsv") != check:
            raise ValueError(label + " incomplete results")
    report = {"literal_fields": len(rows), "rows_per_host": 5*len(rows), "surface": SURFACE,
              "dependencies": {p.name: digest(p) for p in dependencies},
              "hosts": {k: digest(v) for k, v in hosts.items()},
              "files": {s: digest(out/s) for s in ("Inline.dll", "fields.tsv", "cases.tsv")},
              "scope": "compiler-inlined values only, no direct field access credit"}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print(check[-1])


if __name__ == "__main__":
    main()
