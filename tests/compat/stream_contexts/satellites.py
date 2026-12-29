"""Compare same-name satellite resources through stream loads and explicit registrations."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from verify import INPUTS, PROJECT, run


PAYLOADS = {
    "Fr": ("fr", 42), "De": ("de", 27), "Neutral": ("", 8),
    "FrOther": ("fr", 31), "FrCa": ("fr-CA", 75),
}
PRIVATE = {
    "FrenchFirst": 255, "GermanFirst": 255, "Specific": 63, "NeutralMiss": 15,
    "SatelliteFirst": 15, "NeutralFirst": 15, "DifferentOwners": 31, "Recover": 31,
    "KeepStreams": 7,
}
SCENARIOS = {
    "private": ((), PRIVATE),
    "single": (("Fr",), {"ExactVersion": 15, "MissingDefault": 7, "Supplement": 7}),
    "pair": (("Fr", "De"), {"ExactVersion": 15, "Registered": 31, "MissingDefault": 7}),
    "reverse": (("De", "Fr"), {"ExactVersion": 15, "Registered": 31, "MissingDefault": 7}),
    "mixed": (("De", "Neutral", "Fr"), {"ExactVersion": 15, "Registered": 31, "NeutralDefault": 15}),
    "neutral": (("Neutral", "Fr", "De"), {"ExactVersion": 15, "Registered": 31, "NeutralDefault": 15}),
}
LOCAL = {
    "strict": (("Fr", "De"), {"StrictRegistration": 15}),
    "ambiguous": (("Fr", "De", "FrOther", "Neutral"), {"Ambiguous": 31}),
    "ambiguous_reverse": (("Neutral", "FrOther", "De", "Fr"), {"Ambiguous": 31}),
}


def build(work, *, caller_name="SatelliteStreams", resources=()):
    # Project references only order the build. No payload is a static dependency
    # or a culture subdirectory next to the executable.
    caller = work / "caller"
    caller.mkdir()
    items = []
    images = {}
    for tag, (culture, value) in PAYLOADS.items():
        directory = work / ("input_" + tag)
        directory.mkdir()
        project = PROJECT.format(
            name="Probe.resources", output="Library",
            resource='<EmbeddedResource Include="payload.bin" LogicalName="Neutral.bin" />',
        )
        project = project.replace("</PropertyGroup>",
                                  f"<PackageId>Satellite{tag}</PackageId>\n"
                                  "    <AssemblyVersion>2.1.0.0</AssemblyVersion>\n  </PropertyGroup>")
        (directory / "Input.csproj").write_text(project, encoding="utf-8")
        (directory / "payload.bin").write_bytes(bytes((value, 0, 255)))
        source = f'[assembly: System.Reflection.AssemblyCulture("{culture}")]\n'
        (directory / "Source.cs").write_text(source, encoding="utf-8")
        relative = f"../{directory.name}"
        output = "bin/Release/net10.0/Probe.resources.dll"
        images[tag] = directory / output
        items.append(f'<ProjectReference Include="{relative}/Input.csproj" '
                     'ReferenceOutputAssembly="false" Private="false" />')
        items.append(f'<EmbeddedResource Include="{relative}/{output}" '
                     f'WithCulture="false" LogicalName="{tag}.dll" />')
    for index, (logical, value) in enumerate(resources):
        name = f"label{index}.bin"
        (caller / name).write_bytes(bytes((value, 11, 7)))
        items.append(f'<EmbeddedResource Include="{name}" WithCulture="false" LogicalName="{logical}" />')
    project = PROJECT.format(name=caller_name, output="Exe", resource="\n    ".join(items))
    (caller / "Input.csproj").write_text(project, encoding="utf-8")
    shutil.copyfile(Path(__file__).with_name(caller_name + ".cs"), caller / "Source.cs")
    run(caller, "dotnet", "build", "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    package = caller / "bin/Release/net10.0"
    isolated = work / "isolated"
    isolated.mkdir()
    for suffix in ("dll", "runtimeconfig.json"):
        name = caller_name + "." + suffix
        shutil.copyfile(package / name, isolated / name)
    for tag, image in images.items():
        print(tag, "SHA256", hashlib.sha256(image.read_bytes()).hexdigest())
    return isolated, images


def verify(work, native):
    isolated, images = build(work)
    dll = "SatelliteStreams.dll"
    tests = {**SCENARIOS, **LOCAL} if native else SCENARIOS
    for label, (tags, cases) in tests.items():
        rows = ["\t".join(["SatelliteStreams", name, *(str(x ^ bits) for x in INPUTS)])
                for name, bits in cases.items()]
        if label in SCENARIOS:
            # Never put a fr/, de/ or fr-CA/ probe directory next to the reference.
            version, *observed = run(isolated, "dotnet", "--fx-version", "10.0.14", dll,
                                     *(tag + ".dll" for tag in tags))
            print(label, version, *observed, sep="\n", flush=True)
            if version != "10.0.14" or observed != rows:
                raise ValueError(f"{label} reference assertions failed before native execution")
            rows = observed
        else:
            print(label, "NovaCLR-only registry check", flush=True)
        table = label + ".tsv"
        (isolated / table).write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")
        if native:
            loads = [arg for tag in tags for arg in ("--load", images[tag])]
            result = run(isolated, native, *loads, dll, table)
            passes = [f"PASS SatelliteStreams::{name} 5" for name in cases]
            passes.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * len(INPUTS)} exceptions=0")
            if result != passes:
                raise RuntimeError(f"{label} unexpected consumer output {result}")
            print(*result, sep="\n", flush=True)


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
        with tempfile.TemporaryDirectory(prefix="novaclr-satellites-") as folder:
            verify(Path(folder).resolve(), native)
