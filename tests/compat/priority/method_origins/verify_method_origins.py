"""Cross-check MethodDef identity across local, imported and private MethodInfo values."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
ENTRIES = ("SameToken", "ExternalThenLocal", "PrivateThenLocal", "ArgumentsAfterFailure", "ValidationRecovery")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def invoke(folder, label, *command):
    result = subprocess.run(command, cwd=folder, capture_output=True, timeout=240)
    (folder / (label + ".out")).write_bytes(result.stdout)
    (folder / (label + ".err")).write_bytes(result.stderr)
    if result.returncode or result.stderr:
        raise RuntimeError(f"{label} failed with {result.returncode}\n{result.stdout!r}\n{result.stderr!r}")
    return result.stdout.decode("utf-8").splitlines()


def prepare(folder, dotnet, priority):
    exe = dotnet / "dotnet.exe"
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Runtime.Loader", "System.Reflection", "System.Console",
                 "System.IO", "System.Collections")

    def build(name, source, *links, executable=False):
        invoke(folder, name, exe, csc, "-nologo", "-langversion:14", "-nullable:enable", "-codepage:65001",
               "-deterministic", "-optimize+", "-warnaserror+", "-target:exe" if executable else "-target:library",
               *(f"-r:{ref / (lib + '.dll')}" for lib in libraries), f"-out:{name}.dll", source, *links)

    for library in ("East", "West"):
        build(library, priority / "generic_delegate_rebind/Targets.cs", "-define:" + library.upper())
    build("Parts", priority / "closed_overloads/Parts.cs")
    build("Dispatch", priority / "closed_overloads/Dispatch.cs", "-r:Parts.dll")
    build("MethodOrigins", HERE / "MethodOrigins.cs", "-r:East.dll", "-r:West=West.dll",
          "-resource:Parts.dll,First.dll", "-resource:Dispatch.dll,Dispatch.dll", executable=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (folder / "MethodOrigins.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    rows = invoke(folder, "reference", exe, "MethodOrigins.dll")
    if len(rows) != len(ENTRIES):
        raise ValueError("incomplete reference output")
    for name, row in zip(ENTRIES, rows):
        owner, test, *values = row.split("\t")
        if (owner, test) != ("MethodOrigins", name) or len(values) != len(INPUTS):
            raise ValueError(row)
        # The independent oracle must actually exercise the colliding RID
        # and all the intended comparisons. A change of source order can
        # otherwise leave a well-formed fixture without the collision.
        if name != "ExternalThenLocal":
            mask = 63 if name in ("SameToken", "PrivateThenLocal") else 31
            if any((int(value) ^ x) != mask for value, x in zip(values, INPUTS)):
                raise ValueError(row)
    (folder / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")


def audit(folder, managed):
    east = sha256((folder / "East.dll").read_bytes()).hexdigest()
    west = sha256((folder / "West.dll").read_bytes()).hexdigest()
    if east == west:
        raise ValueError("external assemblies must be distinct")
    expected = {
        "System.Reflection.RuntimeMethodInfo::MakeGenericMethod": ("0600874E", 50),
        "System.RuntimeType+RuntimeTypeCache::GetGenericMethodInfo": ("06000913", 45),
        "System.Reflection.RuntimeMethodInfo::GetGenericArguments": ("06008750", 40),
        "System.Reflection.RuntimeMethodInfo::GetGenericMethodDefinition": ("06008751", 15),
        "System.Reflection.RuntimeMethodInfo::CreateDelegateInternal": ("0600874D", 5),
        "System.RuntimeType::GetMethodImplCommon": ("06000865", 10),
        "System.DefaultBinder::SelectMethod": ("060011E9", 10),
        "System.RuntimeType::ValidateGenericArguments": ("06000841", 5),
        "System.Reflection.MethodBase::get_IsConstructedGenericMethod": ("06008529", 15),
        "Projects.Router::Apply": ("06000003", 5),
    }
    seen = Counter()
    for line in managed.read_text(encoding="utf-8").splitlines():
        case, _, _, _, _, image, token, name, event = line.split("\t")
        if name not in expected:
            continue
        if (image != (east if name == "Projects.Router::Apply" else CORE) or
                token != expected[name][0] or event == "service"):
            raise ValueError(line)
        if name == "System.RuntimeType::ValidateGenericArguments" and case != "MethodOrigins::ValidationRecovery":
            raise ValueError(line)
        if name == "Projects.Router::Apply" and case != "MethodOrigins::ExternalThenLocal":
            raise ValueError(line)
        seen[name, event] += 1
    for name, (_, count) in expected.items():
        if seen[name, "enter"] != count or seen[name, "return"] + seen[name, "unwind"] != count:
            raise ValueError((name, count, seen))
    for event in ("throw", "unwind"):
        if seen["System.RuntimeType::ValidateGenericArguments", event] != len(INPUTS):
            raise ValueError((event, seen))
    print(f"verified {len(expected)} managed paths and constraint failure recovery")


def verify(folder, args):
    dotnet = args.dotnet.resolve(strict=True)
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    if sha256((fx / "System.Private.CoreLib.dll").read_bytes()).hexdigest() != CORE:
        raise ValueError("unexpected CoreLib")
    priority = args.priority_root.resolve(strict=True)
    prepare(folder, dotnet, priority)
    expected = [f"PASS MethodOrigins::{name} {len(INPUTS)}" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(ENTRIES)} rows={len(ENTRIES) * len(INPUTS)} exceptions=0")
    for label, host in (("plain", args.plain), ("audit", args.audit)):
        images = ["East.dll", "West.dll", fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
        if label == "audit":
            images.reverse()
        load = [option for image in images for option in ("--load", image)]
        extra = ["raw.tsv", "managed.tsv"] if label == "audit" else []
        rows = invoke(folder, label, host.resolve(strict=True), *load, "MethodOrigins.dll", "cases.tsv", *extra)
        if rows != expected:
            raise ValueError(rows)
        print(label, rows[-1], flush=True)
    audit(folder, folder / "managed.tsv")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--priority-root", type=Path, default=HERE.parent)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--output", type=Path, help="new directory for the isolated fixture, oracle and host logs")
    options = parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True)
        verify(options.output.resolve(), options)
    else:
        with tempfile.TemporaryDirectory(prefix="method-origins-") as work:
            verify(Path(work), options)
