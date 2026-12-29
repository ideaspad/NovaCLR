"""Inventory the pinned .NET 10 reference contract without loading candidate code."""

import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
PACK = "Microsoft.NETCore.App.Ref"
VERSION = "10.0.14"
PACK_HASH = "bc0f6d6649266102de76bfdcd0cf08b38ffec316e5f0d4d73ba3ae7bdd34d42b"
MEMBERS = ("constructor", "method", "field", "property", "event")
COLUMNS = ("type", "nestedType", "members", *MEMBERS, "accessor", "storage", "forwarder",
           "nestedForwarder", "externalForwarder", "hiddenExport")


def require(value, reason):
    if not value:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def invoke(cwd, *args):
    result = subprocess.run(["dotnet", *args], cwd=cwd, check=True, timeout=180, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace")
    return result.stdout.strip()


def default_pack():
    sdk = shutil.which("dotnet")
    require(sdk, "dotnet missing")
    return Path(sdk).resolve().parent / "packs" / PACK / VERSION


def inputs(pack):
    root = ET.parse(pack / "data/FrameworkList.xml").getroot()
    require(root.get("FrameworkName") == "Microsoft.NETCore.App" and
            root.get("TargetFrameworkVersion") == "10.0", "wrong framework")
    expected = {}
    for entry in root.findall("./File[@Type='Managed']"):
        name = entry.attrib["AssemblyName"]
        require(entry.attrib["Path"] == f"ref/net10.0/{name}.dll" and name not in expected,
                f"invalid reference path or duplicate: {name}")
        expected[name] = entry.attrib
    refs = pack / "ref/net10.0"
    files = sorted(refs.glob("*.dll"), key=lambda p: p.name)
    require({p.stem for p in files} == set(expected), "incomplete reference assembly set")
    hashes = {p.stem: digest(p) for p in files}
    packed = "".join(f"{name}.dll:{sha}\n" for name, sha in hashes.items()).encode()
    require(hashlib.sha256(packed).hexdigest() == PACK_HASH, "wrong reference pack digest")
    return refs, hashes, expected


def build(work):
    # Force an offline restore even on machines with user-level feeds installed.
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>",
        encoding="utf-8")
    (work / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    require(invoke(work, "--version") == SDK, f"requires .NET SDK {SDK}")
    for path in ("Surface.csproj", "Signatures.cs", "Program.cs"):
        shutil.copyfile(HERE / path, work / path)
    invoke(work, "build", "Surface.csproj", "-o", "out", "-c", "Release", "-p:Platform=AnyCPU",
           "-p:NuGetAudit=false", "--configfile", "NuGet.Config", "--nologo")
    return work / "out/Surface.dll"


def record_member(item, seen):
    # Tokens locate metadata within one module. They must not split equal API
    # signatures. Method semantics also cannot turn one MethodDef into two APIs.
    kind = item["kind"]
    table = "method" if kind in ("method", "accessor", "constructor") else kind
    key = (item["assembly"], item["type"], table, item["name"], item["signature"])
    require(key not in seen, f"duplicate visible member: {key}")
    seen.add(key)


def summarize(output, hashes, expected):
    details = output / "surface.jsonl"
    counts = {name: Counter() for name in hashes}
    identities = {}
    external = Counter()
    members = set()
    with details.open(encoding="utf-8") as rows:
        for line in rows:
            item = json.loads(line)
            name, kind = item["assembly"], item["kind"]
            if kind == "assembly":
                require(name not in identities and item["sha256"] == hashes[name] and
                        item["version"] == expected[name]["AssemblyVersion"] and
                        item["publicKeyToken"] == expected[name]["PublicKeyToken"],
                        f"assembly identity mismatch: {name}")
                identities[name] = item
                continue
            require(kind in COLUMNS and name in identities, "unexpected surface record")
            row = counts[name]
            row[kind] += 1
            if kind in MEMBERS or kind == "accessor":
                record_member(item, members)
            if kind in MEMBERS:
                row["members"] += 1
            if kind in ("type", "forwarder") and item["nested"]:
                row["nested" + kind.capitalize()] += 1
            if kind == "externalForwarder":
                external[item["target"].split(",")[0]] += 1
    require(identities.keys() == hashes.keys(), "lost assembly")
    table = output / "assemblies.csv"
    total = Counter()
    with table.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["assembly", "version", "publicKeyToken", "sha256", *COLUMNS])
        for name, row in counts.items():
            total.update(row)
            identity = identities[name]
            writer.writerow([name, identity["version"], identity["publicKeyToken"],
                             hashes[name], *(row[k] for k in COLUMNS)])
    summary = {
        "format": 1, "scope": "declared-public-cli", "sdk": SDK, "pack": PACK, "version": VERSION,
        "tfm": "net10.0", "pack_sha256": PACK_HASH, "assemblies": len(hashes),
        "counts": {k: total[k] for k in COLUMNS}, "external_targets": dict(sorted(external.items())),
        "assemblies_csv_sha256": digest(table), "surface_jsonl_sha256": digest(details),
    }
    (output / "summary.json").write_text(json.dumps(summary, indent=2)+"\n",
                                         encoding="utf-8", newline="\n")
    return summary


def scan(work, reader, pack, output):
    require(not output.exists(), "choose a new output directory")
    refs, hashes, expected = inputs(pack)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="surface-", dir=output.parent) as staging:
        staged = Path(staging) / "results"
        staged.mkdir()
        invoke(work, reader, refs, staged / "surface.jsonl")
        result = summarize(staged, hashes, expected)
        staged.rename(output)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", type=Path, help="Microsoft.NETCore.App.Ref/10.0.14 directory")
    parser.add_argument("--out", type=Path, required=True, help="new output directory")
    args = parser.parse_args()
    if args.out.exists():
        sys.exit("Choose a new output directory")
    with tempfile.TemporaryDirectory(prefix="novaclr-api-") as tmp:
        work = Path(tmp)
        summary = scan(work, build(work), (args.pack or default_pack()).resolve(), args.out.absolute())
        print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, ET.ParseError, subprocess.SubprocessError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"Surface inventory failed: {error}")
