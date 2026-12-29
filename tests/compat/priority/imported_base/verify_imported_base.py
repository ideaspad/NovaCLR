"""Compare imported class dispatch with .NET 10 and reject type-confused IL.

Run with --native priority_plain.exe --out NEW. Only valid C# is run on .NET.
The mutated copy must reject both invalid paths and retain the other results.
"""

import argparse
import json
from pathlib import Path
import shutil
import subprocess


OWNER = "ImportedBaseCases"
ENTRIES = ("Plain", "Local", "LocalBase", "Exact", "External", "BaseView", "Inherit",
           "InheritOther", "Nested", "GenericOverride", "Mixed", "MixedReverse",
           "FromLibrary", "FromLibraryOther", "LibraryBaseView", "MultipleScopes",
           "MultipleLibraryScopes", "Collection", "LibraryNull", "ForwardLocal", "ForwardExternal",
           "DistinctSlots", "LibraryState", "Identity", "Null")
ORACLE = """
using System;
using System.Reflection;

var owner = typeof(ImportedBaseCases);
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
foreach (var name in args)
{
    var method = owner.GetMethod(name, BindingFlags.Public | BindingFlags.Static);
    var function = method.CreateDelegate<Converter<int, int>>();
    Console.WriteLine(owner.Name + "\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, function)));
}
foreach (var name in new[] { "Pair", "FromLibrary", "MultipleLibraryScopes" })
{
    var method = owner.GetMethod(name, BindingFlags.NonPublic | BindingFlags.Public | BindingFlags.Static);
    Console.Error.WriteLine($"{name} {method.MetadataToken:X8} {Convert.ToHexString(method.GetMethodBody().GetILAsByteArray())}");
}
"""


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def prepare(root, work):
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    source = Path(__file__).resolve().with_name("ImportedBaseCases.cs")
    oracle = work / "Oracle.cs"
    oracle.write_text(ORACLE, encoding="utf-8")
    dll = work / "Priority.dll"
    across = work / "Across.dll"
    compiler = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-parallel-", "-optimize+",
                "-warnaserror+", "-langversion:14", "-r:" + str(refs / "System.Runtime.dll")]
    subprocess.run(compiler + ["-target:library", "-out:" + str(across), source.with_name("Across.cs")],
                   cwd=work, check=True, timeout=180)
    subprocess.run(compiler + ["-out:" + str(dll), "-r:" + str(across),
                               "-r:" + str(refs / "System.Console.dll"), source, oracle],
                   cwd=work, check=True, timeout=180)
    framework = {"name": "Microsoft.NETCore.App", "version": "10.0.14"}
    settings = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": settings}), encoding="ascii")
    result = subprocess.run(["dotnet", "--fx-version", "10.0.14", dll, *ENTRIES], cwd=work,
                            capture_output=True, timeout=180, check=True)
    (work / "cases.tsv").write_bytes(result.stdout)
    methods = {}
    for line in result.stderr.decode("ascii").splitlines():
        name, token, code = line.split()
        methods[name] = (token, bytes.fromhex(code))
    return dll, methods


def swapped_operands(dll, methods):
    body = methods["Pair"][1]
    # The two boxes precede calls to the same Root.Read slot. Keep both
    # calls intact while changing the first operand from !!0 to !!1.
    image = dll.read_bytes()
    first, second = body[1:6], body[15:20]
    require(image.count(body) == 1 and first != second and
            all(len(part) == 5 and part[0] == 0x8c and part[-1] == 0x1b for part in (first, second)) and
            body[7] == body[21] == 0x6f and body[8:12] == body[22:26], "review Pair IL")
    image = image.replace(body, body[:1] + second + body[6:])

    # Forward.Read<Quiet> must reject a Leaf receiver. Preserve the
    # constructor token and substitute only the call's MethodSpec.
    body = methods["FromLibrary"][1]
    other = methods["MultipleLibraryScopes"][1]
    first, second = body[6:11], other[-7:-2]
    require(image.count(body) == 1 and first != second and body[0] == 0x73 and
            all(len(part) == 5 and part[0] == 0x28 and part[-1] == 0x2b for part in (first, second)),
            "review FromLibrary IL")
    changed = dll.with_name("Swapped.dll")
    changed.write_bytes(image.replace(body, body[:6] + second + body[11:]))
    return changed


def check(native, runtime, dll, rejected=None):
    work = dll.parent
    result = subprocess.run([native, "--load", runtime / "System.Runtime.dll",
                             "--load", runtime / "System.Private.CoreLib.dll", "--load", work / "Across.dll",
                             dll, work / "cases.tsv"],
                            cwd=work, capture_output=True, timeout=180)
    log = dll.with_suffix(".log")
    log.write_bytes(result.stdout + result.stderr)
    lines = [f"PASS {OWNER}::{name} 5" for name in ENTRIES if not rejected or name not in rejected]
    lines.append(f"NovaCLR priority methods={len(ENTRIES)} rows={5 * len(ENTRIES)} exceptions=0")
    require(result.returncode == int(bool(rejected)) and result.stdout.decode("ascii").splitlines() == lines,
            f"unexpected results in {log}")
    errors = result.stderr.decode("utf-8")
    if rejected:
        require(errors.count("status=3") == 5 * len(rejected) and "sentinel overwritten" not in errors,
                f"unexpected refusal in {log}")
        for name, expected in rejected.items():
            require(errors.count(f"{OWNER}::{name} input=") == 5 and
                    errors.count(f"0x{expected}: operand type mismatch") == 5, f"bad diagnostic in {log}")
    else:
        require(not errors, f"unexpected errors in {log}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    root = Path(shutil.which("dotnet")).resolve().parent
    runtime = root / "shared/Microsoft.NETCore.App/10.0.14"
    assembly, methods = prepare(root, args.out.resolve())
    check(args.native.resolve(), runtime, assembly)
    failures = {"MultipleScopes": methods["Pair"][0] + " IL_0001",
                "FromLibrary": methods["FromLibrary"][0] + " IL_0006"}
    check(args.native.resolve(), runtime, swapped_operands(assembly, methods), failures)
    print(f"PASS {5 * len(ENTRIES)} matches, 10 refusals, {5 * (len(ENTRIES) - 2)} unaffected rows")
