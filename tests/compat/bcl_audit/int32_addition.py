"""TASK-034. Compare physical Int32 addition bodies to .NET 10.0.14.

Run in x64 Developer PowerShell with --build RELEASE_DIR --out NEW_DIRECTORY.
Only the reference process performs interface dispatch. The native test loads
the very same implementation image and calls the two private MethodDefs.
Any mismatch or unexpected diagnostic exits nonzero.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, digest
from external_cases import build
from migration import ROOT, require


REFERENCE = r"""
using System;
using System.Globalization;
using System.Numerics;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
var owner = typeof(int);
var map = owner.GetInterfaceMap(typeof(IAdditionOperators<int, int, int>));
Console.Error.WriteLine(owner.Assembly.Location);
int[] samples = [0, 1, -1, 2, -2, int.MaxValue, int.MinValue, int.MaxValue - 1,
                 int.MinValue + 1, 1073741824, -1073741824, 123456789, -987654321];
foreach (var op in new[] {"op_Addition", "op_CheckedAddition"})
{
    int index = Array.FindIndex(map.InterfaceMethods, m => m.Name == op);
    MethodInfo target = map.TargetMethods[index];
    if (target.DeclaringType != owner || !target.IsStatic || !target.IsPrivate || target.IsGenericMethod)
        throw new Exception(op);
    var il = Convert.ToHexString(target.GetMethodBody().GetILAsByteArray());
    var sig = Convert.ToHexString(target.Module.ResolveSignature(target.MetadataToken));
    string token = target.MetadataToken.ToString("X8");
    Console.Error.WriteLine($"{map.InterfaceMethods[index].MetadataToken:X8}\t{token}\t{target.Name}\t{sig}\t{il}");
    var call = target.CreateDelegate<Func<int, int, int>>();
    foreach (int x in samples)
    foreach (int y in samples)
    {
        try
        {
            int value = call(x, y);
            Console.WriteLine($"{token}\t{x}\t{y}\t{value}");
        }
        catch (OverflowException)
        {
            Console.WriteLine($"{token}\t{x}\t{y}\tSystem.OverflowException");
        }
    }
}
"""


def verify(build_dir, out):
    out.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>" + PROJECT
    reference = build(out / "reference", "Reference", REFERENCE, project)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", reference],
                            check=True, capture_output=True, timeout=60)
    runtime, *mapping = oracle.stderr.decode("utf-8").splitlines()
    core = Path(runtime)
    require(digest(core) == CORE, "unexpected CoreLib image")
    name = "System.Numerics.IAdditionOperators<System.Int32,System.Int32,System.Int32>."
    require(mapping == [
        f"060031F7\t0600167E\t{name}op_Addition\t0002080808\t0203582A",
        f"060031F8\t0600167F\t{name}op_CheckedAddition\t0002080808\t0203D62A",
    ], f"unexpected interface map {mapping}")
    (out / "map.tsv").write_text("\n".join(mapping) + "\n", encoding="utf-8")
    (out / "expected.tsv").write_bytes(oracle.stdout)

    source = Path(__file__).resolve().with_suffix(".cpp")
    subprocess.run(["cl", "/nologo", "/EHsc", "/MD", "/O2", "/DNDEBUG", "/std:c++17", "/W4", "/WX",
                    "/utf-8", "/I" + str(ROOT / "src"), "/I" + str(ROOT / "docs/contracts"),
                    source, build_dir / "novaclr.lib"], cwd=out, check=True, timeout=240)
    run = subprocess.run([out / "int32_addition.exe", core], stdout=subprocess.PIPE, timeout=120)
    (out / "actual.tsv").write_bytes(run.stdout)
    run.check_returncode()
    expected = oracle.stdout.splitlines()
    actual = run.stdout.splitlines()
    require(len(expected) == len(actual) == 338, "missing addition cases")
    for i, (want, got) in enumerate(zip(expected, actual), 1):
        require(want == got, f"row {i}: expected {want!r}, got {got!r}")
    require(digest(core) == CORE, "CoreLib changed during test")
    print("PASS Int32 physical MethodDefs: 169 unchecked, 169 checked (37 overflow), ABI and interpreter")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    verify(args.build.resolve(), args.out.resolve())
