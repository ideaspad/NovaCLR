"""Rebuild the offline .NET 10 inventory, check fixtures, reject pack drift."""

from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools/compat/surface"))
from run import build, default_pack, inputs, invoke, record_member, require, scan


def fixture(work, reader):
    for name in ("Shape", "Facade"):
        folder = work / name
        folder.mkdir()
        shutil.copyfile(HERE / f"{name}.cs", folder / f"{name}.cs")
        dependency = ('<ItemGroup><ProjectReference Include="../Shape/Shape.csproj"/></ItemGroup>'
                      if name == "Facade" else "")
        (folder / f"{name}.csproj").write_text(
            '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
            '<LangVersion>14.0</LangVersion><AllowUnsafeBlocks>true</AllowUnsafeBlocks>'
            f'</PropertyGroup>{dependency}</Project>', encoding="utf-8")
    dlls = work / "fixtures"
    invoke(work, "build", "Facade/Facade.csproj", "-o", dlls, "-c", "Release",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    inventory = work / "fixture.jsonl"
    invoke(work, reader, dlls, inventory)
    rows = [json.loads(line) for line in inventory.read_text(encoding="utf-8").splitlines()]
    types = {r["type"] for r in rows if r["kind"] == "type"}
    require(types == {"Fixture.Box`1", "Fixture.Box`1+Inner", "Fixture.State"},
            f"unexpected public type set: {types}")
    exports = {r["type"] for r in rows if r["kind"] == "forwarder"}
    require(exports == {"Fixture.Box`1", "Fixture.Box`1+Inner"}, "missing nested export")
    require(all(r["target"].startswith("Shape, ") for r in rows if r["kind"] == "forwarder"),
            "wrong forwarder target")
    counts = Counter(r["kind"] for r in rows)
    for kind, expected in {"method": 4, "constructor": 2, "property": 2, "event": 1,
                           "accessor": 4, "field": 4, "storage": 1}.items():
        require(counts[kind] == expected, f"{kind} count mismatch: {counts}")
    mapped = [r for r in rows if r.get("name") == "Map"]
    require({r["signature"] for r in mapped} == {
        "cc=00 arity=0 required=1 (!0)->!0",
        "cc=00 arity=0 required=1 (!0&)->!0",
        "cc=10 arity=1 required=2 (Int32&,!!0[rank=2,sizes=,bounds=0,0])->!!0",
    }, f"wrong overloads: {mapped}")
    generic = next(r for r in mapped if r["generics"])
    require(generic["parameters"][0]["flags"] & 2, "out metadata lost")
    require(len({r["blob"] for r in mapped}) == 3, "missing distinct CLI signatures")
    seen = set()
    for method in mapped:
        record_member(method, seen)
    reject("duplicate visible member", record_member, dict(mapped[0], token="060000FF"), seen)
    record_member(dict(mapped[0], assembly="Other"), seen)
    require(any(r.get("name") == "Callback" and "fnptr" in r["signature"] for r in rows),
            "function pointer lost")
    require(any(r.get("name") == "get_Unrelated" and r["kind"] == "method" for r in rows),
            "ordinary method treated as accessor")
    require(all(r.get("name") not in {"set_Number", "Leak", "Excluded", "HiddenMethod"} for r in rows),
            "non-public method leaked")
    # No host probing: without Shape, the facade remains an external edge.
    (dlls / "Shape.dll").unlink()
    invoke(work, reader, dlls, work / "unbound.jsonl")
    unbound = [json.loads(s) for s in (work / "unbound.jsonl").read_text(encoding="utf-8").splitlines()]
    require(set(r["kind"] for r in unbound) == {"assembly", "externalForwarder"},
            "unresolved forwarder counted as API")


def reject(reason, function, *args):
    try:
        function(*args)
    except ValueError as error:
        require(reason in str(error), f"unexpected rejection: {error}")
        return
    raise AssertionError(f"accepted invalid input: {reason}")


def regression(work, reader):
    pack = default_pack()
    output = work / "result"
    summary = scan(work, reader, pack, output)
    for name in ("summary.json", "assemblies.csv"):
        # A Git checkout may normalize the two small text baselines to CRLF.
        require((HERE / name).read_text(encoding="utf-8") == (output / name).read_text(encoding="utf-8"),
                f"reference drift: {name}")
    reject("new output directory", scan, work, reader, pack, output)
    clone = work / "damaged"
    (clone / "data").mkdir(parents=True)
    shutil.copyfile(pack / "data/FrameworkList.xml", clone / "data/FrameworkList.xml")
    refs = clone / "ref/net10.0"
    refs.mkdir(parents=True)
    reject("incomplete reference assembly set", inputs, clone)
    for dll in (pack / "ref/net10.0").glob("*.dll"):
        shutil.copyfile(dll, refs / dll.name)
    (refs / "System.Runtime.dll").write_bytes(b"bad reference")
    reject("wrong reference pack digest", inputs, clone)
    print(f"NET10 reference inventory OK: {summary['assemblies']} assemblies, "
          f"{summary['counts']['type']} public types, {summary['counts']['members']} members")


def main():
    work = Path(tempfile.mkdtemp(prefix="novaclr-surface-test-"))
    try:
        reader = build(work)
        fixture(work, reader)
        print("Nested visibility, signatures, accessors and forwarding OK", flush=True)
        regression(work, reader)
    except Exception as error:
        if isinstance(error, subprocess.CalledProcessError):
            print(error.stdout, file=sys.stderr)
        print(f"Retained failed fixture: {work}", file=sys.stderr)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
