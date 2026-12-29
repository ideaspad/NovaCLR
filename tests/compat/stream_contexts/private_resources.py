"""Bind resources to the defining image of a Type in a collectible load context."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from stream_types import check, oracle, string_resources
from verify import PROJECT, run


CASES = {"Explicit": 7, "Dynamic": 31, "Nested": 31, "Distinct": 63,
         "Culture": 15, "OwnerLifetime": 7, "Missing": 15, "Resolver": 63}
PAYLOADS = (("A", "", "first"), ("B", "", "second"), ("Fr", "fr", "french"), ("De", "de", "german"))
TYPES = """namespace Store.Labels { public class Group { public class Item { } } }
namespace Store.Other { public class Box { public class Nested { public class Item { } } } }
namespace Store.Absent { public class Group { public class Item { } } }
public class Group { public class Item { } }
"""


def build(work, entry="PrivateResources"):
    caller = work / "caller"
    caller.mkdir()
    items = string_resources(caller, (("Store.Labels.Item", "caller"), ("Store.Absent.Item", "fallback")))
    for tag, culture, value in PAYLOADS:
        folder = work / ("input_" + tag)
        folder.mkdir()
        resources = string_resources(folder, (("Store.Labels.Item", value), ("Store.Other.Item", value + "-other"),
                                              ("Item", value + "-global")))
        project = PROJECT.format(name="Parcel.resources", output="Library", resource="\n    ".join(resources))
        project = project.replace("</PropertyGroup>", f"<PackageId>Parcel{tag}</PackageId>\n  </PropertyGroup>")
        (folder / "Input.csproj").write_text(project, encoding="utf-8")
        code = f'[assembly: System.Reflection.AssemblyCulture("{culture}")]\n' + TYPES
        (folder / "Source.cs").write_text(code, encoding="utf-8")
        source = f"../{folder.name}"
        items.append(f'<ProjectReference Include="{source}/Input.csproj" '
                     'ReferenceOutputAssembly="false" Private="false" />')
        items.append(f'<EmbeddedResource Include="{source}/bin/Release/net10.0/Parcel.resources.dll" '
                     f'WithCulture="false" LogicalName="{tag}.dll" />')
    project = PROJECT.format(name=entry, output="Exe", resource="\n    ".join(items))
    (caller / "Input.csproj").write_text(project, encoding="utf-8")
    shutil.copyfile(Path(__file__).with_name(entry + ".cs"), caller / "Source.cs")
    run(caller, "dotnet", "build", "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    # Only embedded bytes can supply the four payloads at execution time.
    folder = work / "isolated"
    folder.mkdir()
    for suffix in ("dll", "runtimeconfig.json"):
        name = entry + "." + suffix
        shutil.copyfile(caller / "bin/Release/net10.0" / name, folder / name)
    for tag, _, _ in PAYLOADS:
        payload = work / ("input_" + tag) / "bin/Release/net10.0/Parcel.resources.dll"
        print(tag, "SHA256", hashlib.sha256(payload.read_bytes()).hexdigest())
    return folder


def verify(work, native):
    folder = build(work)
    dll = "PrivateResources.dll"
    print(dll, "SHA256", hashlib.sha256((folder / dll).read_bytes()).hexdigest())
    rows = oracle(folder, dll, CASES)
    if native:
        check(folder, native, [], "private", rows, CASES, dll)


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
        with tempfile.TemporaryDirectory(prefix="novaclr-private-resources-") as folder:
            verify(Path(folder).resolve(), native)
