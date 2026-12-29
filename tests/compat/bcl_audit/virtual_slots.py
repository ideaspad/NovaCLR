"""TASK-029: compare two sealed slot families on one inheritance chain.

Python 3.11+, SDK 10.0.403, runtime 10.0.14 and Windows x64 native hosts.
python -B tests/compat/bcl_audit/virtual_slots.py --native BUILD/compat_typed_dispatch.exe --hosts HOSTS --out NEW
Exit zero only on matching target maps, rejection controls and ABI results.
The fresh output folder retains sources, reference rows, DLL and native logs.
"""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess


# Keep the typed_dispatch consumer's 14 maps, 12 entries, five unsupported
# shapes and two corruptions. Move its sibling slots onto a single chain.
CHANGES = (
    ("class Hidden : Middle", "class Hidden : Final"),
    ("sealed class Leaf : Hidden", "class Leaf : Hidden"),
    ("public override int Score(int x) => x + 5;",
     "public sealed override int Score(int x) => x + 5;"),
    ("class Beyond : Final", "class Beyond : Leaf"),
    ("public static int Original(int x) => BaseSlot(new Root(), x);",
     """public static int Both(int x)
    {
        var receiver = new Beyond();
        return unchecked(BaseSlot(receiver, x) * 31 + NewSlot(receiver, x));
    }"""),
    ("public static int Override(int x) => BaseSlot(new Middle(), x);",
     "public static int BeyondNew(int x) => NewSlot(new Beyond(), x);"),
)

IDENTITY = """
MethodInfo Score(Type owner) => owner.GetMethod("Score", declared, [typeof(int)])!;
var original = Score(typeof(Root));
var first = Score(typeof(Final));
var hidden = Score(typeof(Hidden));
var second = Score(typeof(Leaf));
if (!first.IsFinal || !second.IsFinal || !hidden.Attributes.HasFlag(MethodAttributes.NewSlot) ||
    first.GetBaseDefinition() != original || hidden.GetBaseDefinition() != hidden ||
    second.GetBaseDefinition() != hidden || typeof(Beyond).BaseType != typeof(Leaf))
    throw new InvalidOperationException("Unexpected sealed/newslot fixture");
"""

INPUTS = (0, 1, -1, -2147483648, 2147483647)
SUMMARY = "maps=14 calls=84 unsupported=5 invalid=2"


def changed(source, replacements):
    for old, new in replacements:
        if source.count(old) != 1:
            raise ValueError(f"Review typed_dispatch fixture change: {old}")
        source = source.replace(old, new)
    return source


def prepare(source, work):
    (work / "Oracle").mkdir()
    for project in ("Dispatch.csproj", "Oracle/Oracle.csproj"):
        shutil.copyfile(source / project, work / project)
    fixture = changed((source / "Dispatch.cs").read_text(encoding="utf8"), CHANGES)
    (work / "Dispatch.cs").write_text(fixture, encoding="utf8")
    oracle = changed((source / "Oracle/Program.cs").read_text(encoding="utf8"), (
        ("using var writer", IDENTITY + "using var writer"),
        ("-1, 0, 3, 127", "-1, 0, 1, 127"),
        ('writer.WriteLine($"X {typeof(Root).GetMethod("Score", [typeof(int)])!.MetadataToken} " +\n'
         '                 $"{typeof(Middle).GetMethod("Score", [typeof(int)])!.MetadataToken}");',
         'writer.WriteLine($"X {hidden.MetadataToken} {second.MetadataToken}");'),
    ))
    (work / "Oracle/Program.cs").write_text(oracle, encoding="utf8")


def write_cases(work):
    cases = {}
    for row in (work / "rows.txt").read_text(encoding="utf8").splitlines():
        if row.startswith("I "):
            _, name, arg, result = row.split()
            values = cases.setdefault(name, {})
            if int(arg) in values:
                raise ValueError(f"Duplicate {name}({arg})")
            values[int(arg)] = int(result)
    if len(cases) != 12 or any(len(values) != 7 for values in cases.values()):
        raise ValueError("Incomplete reference rows")
    with (work / "cases.tsv").open("w", encoding="utf8") as stream:
        for name, values in cases.items():
            print("DispatchCases", name, *(values[x] for x in INPUTS), sep="\t", file=stream)
    return list(cases)


def verify(work, source, native, hosts):
    prepare(source, work)
    env = dict(os.environ, TEMP=str(work), TMP=str(work))
    env.pop("PLATFORM", None)

    def run(label, *command):
        result = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=240)
        log = work / (label + ".log")
        log.write_bytes(result.stdout + result.stderr)
        if result.returncode or result.stderr.strip():
            raise RuntimeError(f"{label} failed ({result.returncode}), see {log}")
        return result.stdout.decode("utf8").splitlines()

    if run("sdk", "dotnet", "--version") != ["10.0.403"]:
        raise RuntimeError("Expected SDK 10.0.403")
    run("build", "dotnet", "build", "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work / "artifacts", "--disable-build-servers", "-m:1",
        "-p:NuGetAudit=false", "--nologo")
    output = work / "artifacts/bin/Oracle/release"
    dll = output / "Dispatch.dll"
    if run("reference", "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll") != ["10.0.14", SUMMARY]:
        raise ValueError("Reference version or coverage mismatch")
    print("Dispatch.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest())
    names = write_cases(work)
    if run("dispatch", native, dll, "rows.txt") != [SUMMARY]:
        raise ValueError("Incomplete NovaCLR target or execution checks")
    print("NovaCLR", SUMMARY)
    expected = [f"PASS DispatchCases::{name} 5" for name in names]
    expected.append("NovaCLR priority methods=12 rows=60 exceptions=0")
    for host in ("priority_plain", "bcl_audit_host"):
        if run(host, hosts / (host + ".exe"), dll, "cases.tsv") != expected:
            raise ValueError(f"{host} coverage mismatch")
        print(host, expected[-1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True, help="compat_typed_dispatch executable")
    parser.add_argument("--hosts", type=Path, required=True, help="priority_plain and bcl_audit_host directory")
    parser.add_argument("--out", type=Path, required=True, help="fresh output directory")
    parser.add_argument("--fixture", type=Path, default=Path(__file__).resolve().parents[1] / "typed_dispatch")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    verify(args.out.resolve(), args.fixture.resolve(), args.native.resolve(), args.hosts.resolve())
