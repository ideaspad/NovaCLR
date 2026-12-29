"""Exercise the general resolver on a second, independently built caller and dependency."""
import argparse
from pathlib import Path
import subprocess
from migration import require, run


def build(folder, name, code, project):
    folder.mkdir(parents=True)
    (folder / (name + ".csproj")).write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
        + project + '</Project>', encoding="utf-8")
    (folder / (name + ".cs")).write_text(code, encoding="utf-8")
    subprocess.run(["dotnet", "build", "-c", "Release", "-p:NuGetAudit=false", "--nologo"],
                   cwd=folder, check=True, timeout=180)
    return folder / "bin/Release/net10.0" / (name + ".dll")


def verify(host, out):
    out.mkdir(parents=True)
    def library(label, body, version=1):
        return build(out / label, "Numbers", "namespace Demo; public static class Calc {" + body + "}",
                     f"<AssemblyVersion>{version}.0.0.0</AssemblyVersion></PropertyGroup>")

    code = "public static int Combine(int a, int b) => unchecked(a * 3 + b);"
    dependency = library("valid", code + """
        [System.Runtime.CompilerServices.UnsafeAccessor(
            System.Runtime.CompilerServices.UnsafeAccessorKind.Method, Name = "GetHashCode")]
        public static extern int Access(int receiver);
    """)
    caller = build(out / "caller", "App", """
public static class Entry {
    public static int Invoke(int x) => Demo.Calc.Combine(x, 11);
    public static void Main() {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        System.Console.WriteLine("Entry\\tInvoke\\t" + string.Join("\\t", System.Array.ConvertAll(values, Invoke)));
    }
}""", '<OutputType>Exe</OutputType></PropertyGroup><ItemGroup>'
              '<ProjectReference Include="../valid/Numbers.csproj"/></ItemGroup>')
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=60)
    cases = out / "cases.tsv"
    cases.write_bytes(oracle)
    require("PASS Entry::Invoke 5" in run(host, "--load", dependency, caller, cases), "external arithmetic")
    access = out / "access.tsv"
    access.write_text("Demo.Calc\tAccess\t0\t1\t-1\t-2147483648\t2147483647\n", encoding="ascii")
    error = run(host, dependency, access, status=1)
    require("resolve failed status=5" in error, error)
    print("PASS metadata-only accessor loads but cannot be invoked")
    for label, invalid in [
        ("version", library("version", code, 2)),
        ("signature", library("signature", "public static int Combine(int a, uint b) => a;")),
        ("private", library("private", code.replace("public", "private"))),
        ("initializer", library("initializer", "static Calc() { throw new System.Exception(); }" + code)),
    ]:
        result = run(host, "--load", invalid, caller, cases, status=1)
        require(result.count("status=5") == 5, label + result)
    print("PASS unrelated scalar library, version/parameter/access/initializer rejection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    opts = parser.parse_args()
    verify(opts.host.resolve(), opts.out.resolve())
