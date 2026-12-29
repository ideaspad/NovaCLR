"""Compare exception source, target and formatted frames with .NET 10.0.14.

Run python -B tests/compat/bcl_audit/exception_stack_cases.py --hosts <priority bin>
--runtime <10.0.14> --out <fresh directory>. Keep the DLLs, expected rows and
host traces together. The SDK builds all inputs and supplies the expected values.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework, reference


# Keep the observable application frames out of the reference JIT's inliner.
# Explicitly test the display policy separately from real return/unwind events.
PROPS = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType></PropertyGroup>"
TAIL = """
using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
namespace Third;

public static class Calc
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Abs(int value) => Math.Abs(value);
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Clamp(int value) => Math.Clamp(9, value, 0);
    [StackTraceHidden, MethodImpl(MethodImplOptions.NoInlining)]
    public static int Hidden(int value) => Math.Abs(value);
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static int Aggressive(int value) => Math.Abs(value);
}
[StackTraceHidden]
public static class HiddenType
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Abs(int value) => Math.Abs(value);
}
"""
MIDDLE = """
using System;
using System.Runtime.CompilerServices;
namespace Second;

public static class Calc
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Abs(int arg) => Third.Calc.Abs(arg);
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Clamp(int arg) => Third.Calc.Clamp(arg);
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Rethrow(int arg)
    {
        try { return Third.Calc.Clamp(arg); }
        catch (ArgumentException) { throw; }
    }
}
"""
# A local attribute with the same full name cannot hide a frame. Its constructor
# is a MethodDef in the user image, unlike the genuine CoreLib constructor.
LOOKALIKE = """
using System;
using System.Runtime.CompilerServices;
namespace System.Diagnostics
{
    internal sealed class StackTraceHiddenAttribute : Attribute { }
}
namespace Other
{
    public static class Calc
    {
#pragma warning disable CS0436
        [System.Diagnostics.StackTraceHidden, MethodImpl(MethodImplOptions.NoInlining)]
#pragma warning restore CS0436
        public static int Abs(int value) => Math.Abs(value);
    }
}
"""
CALLER = r"""
using System;
using System.Diagnostics;
using System.Globalization;
using System.Runtime.CompilerServices;

public static class Entry
{
    private static int Hash(string text)
    {
        if (text == null) return -97;
        int hash = 17;
        for (int i = 0; i < text.Length; ++i) hash = unchecked(31 * hash + text[i]);
        return hash;
    }

    private static void Write(string name, Converter<int, int> method)
    {
        Console.Write("Entry\t" + name);
        foreach (int x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
            Console.Write("\t" + method(x));
        Console.WriteLine();
    }

    [StackTraceHidden, MethodImpl(MethodImplOptions.NoInlining)]
    public static int Last(int x)
    {
        try { return Third.Calc.Hidden(x); }
        catch (Exception error) { return Hash(error.StackTrace); }
    }
"""


def source():
    caller = CALLER
    methods = ["Last"]
    for op in ("Abs", "Clamp", "Rethrow"):
        for prop in ("Source", "TargetSite.Name", "StackTrace"):
            name = prop.split(".")[0] + op
            caller += f"""
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int {name}(int x)
    {{
        try {{ return Second.Calc.{op}(x); }}
        catch (Exception error) {{ return Hash(error.{prop}); }}
    }}
"""
            methods.append(name)
    for name, target in (("Method", "Third.Calc.Hidden"), ("Type", "Third.HiddenType.Abs"),
                         ("Inline", "Third.Calc.Aggressive"), ("Lookalike", "Other.Calc.Abs")):
        caller += f"""
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int {name}(int x)
    {{
        try {{ return {target}(x); }}
        catch (Exception error) {{ return Hash(error.StackTrace); }}
    }}
"""
        methods.append(name)
    caller += """
    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
"""
    caller += "".join(f"        Write(nameof({name}), {name});\n" for name in methods)
    return caller + "    }\n}\n", methods


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    tail = build(out / "tail", "Tail", TAIL, PROPS)
    middle = build(out / "middle", "Middle", MIDDLE, PROPS + reference("Tail", "tail"))
    other = build(out / "other", "Other", LOOKALIKE, PROPS)
    code, methods = source()
    deps = reference("Middle", "middle") + reference("Tail", "tail") + reference("Other", "other")
    caller = build(out / "caller", "Caller", code, "<OutputType>Exe</OutputType>" + PROPS + deps)
    sdk = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         check=True, capture_output=True, timeout=60)
    cases = out / "cases.tsv"
    cases.write_bytes(sdk.stdout)
    rows = sdk.stdout.decode().splitlines()
    require([row.split("\t")[1] for row in rows] == methods and all(row.count("\t") == 6 for row in rows), rows)
    images = [middle, tail, other, *fx]
    hosts = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    (out / "inputs.sha256").write_text("".join(
        f"{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.name}\n"
        for file in [caller, *images, cases, *hosts]), encoding="utf-8")
    logs = []
    for host in hosts:
        extra = [] if host == hosts[0] else [out / "dispatch.tsv", out / "managed.tsv"]
        result = subprocess.run([host, *args(images), caller, cases, *extra], capture_output=True, timeout=120)
        log = result.stdout + result.stderr
        (out / (host.stem + ".log")).write_bytes(log)
        logs.append((result.returncode, log.decode("utf-8")))
    require(logs[0] == logs[1], "stack attribution differs between the two hosts")
    code, log = logs[0]
    expected = f"methods={len(methods)} rows={5 * len(methods)} exceptions=0"
    require(code == 0 and expected in log and "sentinel overwritten" not in log, log)
    print("PASS .NET 10.0.14 exception source, target and frames", expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())

