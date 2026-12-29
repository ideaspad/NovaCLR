"""Read the protected extension independently and reject overlap with public tokens."""

import argparse
import json
from pathlib import Path
import shutil
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools/compat/coverage"))
from assign import check_input, require
from protected import build, default_pack, invoke, scan


def fixture(work, reader):
    source = work / "fixture"
    source.mkdir()
    shutil.copyfile(HERE / "Visibility.cs", source / "Visibility.cs")
    (source / "Visibility.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
        '<LangVersion>14.0</LangVersion></PropertyGroup></Project>', encoding="utf-8")
    invoke(work, "build", "fixture/Visibility.csproj", "-c", "Release", "-o", "dlls",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    field_file = work / "fields.jsonl"
    invoke(work, reader, work / "dlls", work / "fixture.jsonl", field_file)
    fields = [json.loads(line) for line in field_file.read_text(encoding="utf-8").splitlines()]
    require({r["name"]: r["flags"] for r in fields} ==
            {"Field": 0x05, "SharedField": 0x14, "Literal": 0x8054}, "wrong fixture field flags")
    rows = [json.loads(line) for line in (work / "fixture.jsonl").read_text(encoding="utf-8").splitlines()]
    found = {(r["name"], r["kind"], r["visibility"]) for r in rows if r["kind"] != "assembly"}
    for expected in [
        (".ctor", "constructor", "Family"), ("Field", "field", "FamORAssem"),
        ("set_Shared", "accessorOnPublic", "Family"), ("PrivateSetter", "property", "Family"),
        ("get_PrivateSetter", "accessor", "Family"), ("Changed", "event", "FamORAssem"),
        ("add_Changed", "accessor", "FamORAssem"), ("remove_Changed", "accessor", "FamORAssem"),
        ("FamilyType", "type", "Family"), ("Broad", "type", "FamORAssem"),
        ("Exposed", "method", "PublicOnProtected"), ("Nested", "type", "PublicOnProtected"),
    ]:
        require(expected in found, f"missing protected fixture row: {expected}")
    exclude = {"Shared", "get_Shared", "set_PrivateSetter", "PublicMethod", "WithinAssembly",
               "Internal", "Local", "Hidden", "HiddenType", "Inaccessible"}
    require(not any(name in exclude for name, _, _ in found), "invisible or public declaration leaked")
    require(not any("Hidden" in r.get("type", "") for r in rows), "inaccessible path leaked")


def disjoint(protected, surface):
    check_input(surface)
    with protected.open(encoding="utf-8") as stream:
        tokens = {(r["assembly"], r["token"]) for r in map(json.loads, stream) if "token" in r}
    with (surface / "surface.jsonl").open(encoding="utf-8") as stream:
        for row in map(json.loads, stream):
            if "token" in row:
                require((row["assembly"], row["token"]) not in tokens, "overlap with public inventory")


def check(work, surface):
    work.mkdir()
    reader = build(work)
    fixture(work, reader)
    result = work / "family"
    summary = scan(work, reader, result, default_pack())
    for name in ("protected.json", "protected.csv", "protected-fields.jsonl", "protected-semantics.tsv"):
        require((result / name).read_text(encoding="utf-8") == (HERE / name).read_text(encoding="utf-8"),
                f"protected baseline drift: {name}")
    disjoint(result / "protected.jsonl", surface)
    from evidence import inventory
    details = result / "protected.jsonl"
    inventory(details, True)
    damaged = work / "damaged"
    damaged.mkdir()
    fields = result / "protected-fields.jsonl"
    records = [json.loads(line) for line in fields.read_text(encoding="utf-8").splitlines()]
    (damaged / details.name).write_bytes(details.read_bytes())
    first = records[0]["flags"]
    altered = fields.read_bytes().replace(f'"flags":{first}'.encode(), f'"flags":{first ^ 0x10}'.encode(), 1)
    (damaged / fields.name).write_bytes(altered)
    try:
        inventory(damaged / details.name, True)
    except ValueError as exc:
        require("changed protected field flags" in str(exc), "wrong field rejection")
    else:
        raise AssertionError("accepted altered protected field table")
    (damaged / fields.name).write_bytes(fields.read_bytes())
    mappings = result / "protected-semantics.tsv"
    (damaged / mappings.name).write_bytes(mappings.read_bytes().replace(b"0600083F", b"06000840", 1))
    try:
        inventory(damaged / details.name, True)
    except ValueError as exc:
        require("changed protected accessor mapping" in str(exc), "wrong accessor rejection")
    else:
        raise AssertionError("accepted altered protected event mapping")
    print("TASK-049 protected inventory, visibility and disjointness OK", summary["counts"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--surface", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-family-test-") as tmp:
        check(Path(tmp) / "test", args.surface)
