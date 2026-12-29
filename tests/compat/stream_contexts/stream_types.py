"""Compare managed stream identities and resource-name marshalling on .NET 10.0.14."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

from satellites import build
from verify import INPUTS, PROJECT, run


CASES = {
    "LocalName": 1, "LocalStream": 127, "CrossImage": 15, "Wrappers": 31,
    "CompareTypes": 31, "HandleRelations": 63, "AssemblyOfStream": 15,
    "CoreSources": 31, "FromNamespace": 7, "Missing": 1, "Metadata": 255, "OwnerIdentity": 31,
    "BoundaryNames": 127, "CrossCulture": 63, "ResolveNames": 755,
    "EmptyNames": 91, "UnicodeNames": 19,
}
# The archive implementation uses a private stream type outside CoreLib.
# A shared byte store must never fabricate MemoryStream reflection.
EXTERNAL = {"ArchiveEntry": 1}
NAMESPACES = {"ByType": 127, "Explicit": 7, "Missing": 3}
BARE = ("Missing", "BoundaryNames", "EmptyNames", "UnicodeNames")
RESOURCES = (
    ("Warehouse.Locale.Label.bin", 81), ("Warehouse.Other.Label.bin", 82),
    ("Warehouse.Locale.标记.é", 81), ("Warehouse.Locale.标记.\ufffd", 81),
)
PINS = Path(__file__).resolve().parents[3] / "docs/evidence/bcl-signed/icall-inputs.sha256"
DLL = "StreamIdentity.dll"


def string_resources(folder, values):
    items = []
    for index, (base, value) in enumerate(values):
        source = f"bundle{index}.resx"
        xml = f'<root><data name="Origin" xml:space="preserve"><value>{value}</value></data></root>\n'
        (folder / source).write_text(xml, encoding="utf-8")
        items.append(f'<EmbeddedResource Update="{source}" WithCulture="false" LogicalName="{base}.resources" />')
    return items


def namespace_resources(work):
    # A global resource with the same leaf name catches silent cross-namespace
    # fallback. Let the SDK compile actual string resources for all three rows.
    folder = work / "namespaces"
    folder.mkdir()
    values = (("Warehouse.Locale.Item", "locale"), ("Warehouse.Other.Item", "other"), ("Item", "global"))
    items = string_resources(folder, values)
    project = PROJECT.format(name="ResourceNamespaces", output="Exe", resource="\n    ".join(items))
    (folder / "Input.csproj").write_text(project, encoding="utf-8")
    shutil.copyfile(Path(__file__).with_name("ResourceNamespaces.cs"), folder / "Source.cs")
    run(folder, "dotnet", "build", "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    dll = folder / "bin/Release/net10.0/ResourceNamespaces.dll"
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll


def core_library(work):
    prefix = "Microsoft.NETCore.App 10.0.14 ["
    roots = [Path(line[len(prefix):-1]) for line in run(work, "dotnet", "--list-runtimes")
             if line.startswith(prefix) and line.endswith("]")]
    if len(roots) != 1:
        raise ValueError("expected one .NET 10.0.14 runtime")
    core = roots[0] / "10.0.14" / "System.Private.CoreLib.dll"
    pins = {name: sha for sha, name in (row.split("  ") for row in PINS.read_text(encoding="ascii").splitlines())}
    digest = hashlib.sha256(core.read_bytes()).hexdigest()
    if digest != pins[core.name]:
        raise ValueError("need the pinned Windows x64 .NET 10.0.14 CoreLib")
    print(core, digest, flush=True)
    return core


def oracle(folder, dll=DLL, cases=None):
    version, *rows = run(folder, "dotnet", "--fx-version", "10.0.14", dll)
    if cases is None:
        cases = {**CASES, **EXTERNAL}
    expected = ["\t".join([Path(dll).stem, name, *(str(x ^ mask) for x in INPUTS)])
                for name, mask in cases.items()]
    print(version, *rows, sep="\n", flush=True)
    if version != "10.0.14" or rows != expected:
        raise ValueError("stream identity reference assertions failed")
    return dict(zip(cases, rows))


def check(folder, native, images, table, rows, methods, dll=DLL):
    filename = table + ".tsv"
    (folder / filename).write_text("".join(rows[name] + "\n" for name in methods),
                                   encoding="utf-8", newline="\n")
    loads = [arg for image in images for arg in ("--load", image)]
    lines = run(folder, native, *loads, dll, filename)
    expected = [f"PASS {Path(dll).stem}::{name} {len(INPUTS)}" for name in methods]
    expected.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
    if lines != expected:
        raise RuntimeError(f"{table} unexpected consumer output {lines}")
    print(table, *lines, sep="\n", flush=True)


def reject(folder, native, images, table, row, status, reason, dll=DLL):
    filename = table + ".tsv"
    (folder / filename).write_text(row + "\n", encoding="utf-8", newline="\n")
    loads = [arg for image in images for arg in ("--load", image)]
    result = subprocess.run([native, *loads, dll, filename], cwd=folder, text=True, encoding="utf-8",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=200)
    owner, method, *outputs = row.split("\t")
    failures = []
    for x, output in zip(INPUTS, outputs):
        sentinel = 2147483647 if int(output) == -2147483648 else -2147483648
        failures.append(f"{owner}::{method} input={x} expected={output} actual={sentinel} status={status}")
    lines = result.stdout.splitlines()
    summary = f"NovaCLR priority methods=1 rows={len(INPUTS)} exceptions=0"
    if (result.returncode != 1 or lines[0:-1:2] != failures or lines[-1:] != [summary] or
            not all(line.startswith("  invoke: ") and line.endswith(f": {reason} [{dll}!{owner}.{method}]")
                    for line in lines[1:-1:2]) or len(lines) != 2 * len(INPUTS) + 1):
        raise RuntimeError(f"{table} rejection mismatch\n{result.stdout}")
    print(table, "NovaCLR-only", status, reason, "rows", len(INPUTS), flush=True)


def verify(work, native):
    types = namespace_resources(work)
    names = oracle(types.parent, types.name, NAMESPACES)
    if native:
        check(types.parent, native, [], "namespaces", names, NAMESPACES, types.name)
    folder, _ = build(work, caller_name="StreamIdentity", resources=RESOURCES)
    rows = oracle(folder)
    if native:
        core = core_library(folder)
        check(folder, native, [core], "registered", rows, CASES)
        check(folder, native, [], "bare", rows, BARE)
        reject(folder, native, [], "missing_core", rows["LocalName"], 5, "stream class requires registered CoreLib")
        reject(folder, native, [core, core], "duplicate_core", rows["LocalName"], 4, "assembly: ambiguous identity")
        reject(folder, native, [core], "archive", rows["ArchiveEntry"], 5, "unprojected stream storage")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True) if args.native else None
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-stream-identity-") as folder:
            verify(Path(folder).resolve(), native)
