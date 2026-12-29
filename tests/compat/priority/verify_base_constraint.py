"""Compare class-constrained dispatch with .NET 10 and reject a swapped box operand.

Run with --native priority_plain.exe --out NEW. Only valid C# is run on .NET.
The mutated copy must reject all five Pair calls and retain the other results.
"""

import argparse
import json
from pathlib import Path
import shutil
import subprocess


OWNER = "BaseConstraintCases"
ENTRIES = ("Override", "Indirect", "Inherit", "BaseView", "HiddenView", "GenericOverride",
           "DistinctSlots", "MultipleScopes", "DeclaringType", "Collection", "Identity", "NullInherited", "Null")
ORACLE = """
using System;
using System.Reflection;

var owner = typeof(BaseConstraintCases);
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
foreach (var name in args)
{
    var method = owner.GetMethod(name, BindingFlags.Public | BindingFlags.Static);
    var function = method.CreateDelegate<Converter<int, int>>();
    Console.WriteLine(owner.Name + "\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, function)));
}
var pair = owner.GetMethod("Pair", BindingFlags.NonPublic | BindingFlags.Static);
Console.Error.WriteLine($"{pair.MetadataToken:X8} {Convert.ToHexString(pair.GetMethodBody().GetILAsByteArray())}");
"""


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def prepare(root, work):
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    source = Path(__file__).resolve().with_name("BaseConstraintCases.cs")
    oracle = work / "Oracle.cs"
    oracle.write_text(ORACLE, encoding="utf-8")
    dll = work / "BaseConstraint.dll"
    subprocess.run(["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-parallel-", "-optimize+",
                    "-warnaserror+", "-langversion:14", "-out:" + str(dll),
                    "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll"),
                    source, oracle], cwd=work, check=True, timeout=180)
    framework = {"name": "Microsoft.NETCore.App", "version": "10.0.14"}
    settings = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": settings}), encoding="ascii")
    result = subprocess.run(["dotnet", "--fx-version", "10.0.14", dll, *ENTRIES], cwd=work,
                            capture_output=True, timeout=180, check=True)
    (work / "cases.tsv").write_bytes(result.stdout)
    token, body = result.stderr.decode("ascii").split()
    return dll, token, bytes.fromhex(body)


def swapped_operand(dll, body):
    # The two boxes precede calls to the same Root.Read slot. Keep both
    # calls intact while changing the first operand from !!0 to !!1.
    image = dll.read_bytes()
    first, second = body[1:6], body[15:20]
    require(image.count(body) == 1 and first != second and
            all(len(part) == 5 and part[0] == 0x8c and part[-1] == 0x1b for part in (first, second)) and
            body[7] == body[21] == 0x6f and body[8:12] == body[22:26], "review Pair IL")
    changed = dll.with_name("Swapped.dll")
    changed.write_bytes(image.replace(body, body[:1] + second + body[6:]))
    return changed


def check(native, runtime, dll, rejected=None):
    work = dll.parent
    result = subprocess.run([native, "--load", runtime / "System.Runtime.dll",
                             "--load", runtime / "System.Private.CoreLib.dll", dll, work / "cases.tsv"],
                            cwd=work, capture_output=True, timeout=180)
    log = dll.with_suffix(".log")
    log.write_bytes(result.stdout + result.stderr)
    lines = [f"PASS {OWNER}::{name} 5" for name in ENTRIES if not (rejected and name == "MultipleScopes")]
    lines.append(f"NovaCLR priority methods={len(ENTRIES)} rows={5 * len(ENTRIES)} exceptions=0")
    require(result.returncode == int(bool(rejected)) and result.stdout.decode("ascii").splitlines() == lines,
            f"unexpected results in {log}")
    errors = result.stderr.decode("utf-8")
    if rejected:
        require(errors.count(f"{OWNER}::MultipleScopes input=") == 5 and errors.count("status=3") == 5 and
                errors.count(f"0x{rejected} IL_0001: operand type mismatch") == 5 and
                "sentinel overwritten" not in errors, f"unexpected refusal in {log}")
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
    assembly, method, code = prepare(root, args.out.resolve())
    check(args.native.resolve(), runtime, assembly)
    check(args.native.resolve(), runtime, swapped_operand(assembly, code), method)
    print(f"PASS {5 * len(ENTRIES)} matches, 5 refusals, {5 * (len(ENTRIES) - 1)} unaffected rows")
