"""Compare collection callbacks that allocate, collect and throw with .NET 10.0.14.

Run python -B tests/compat/bcl_audit/callback_cases.py --hosts <priority bin>
--runtime <10.0.14> --out <fresh directory>. The SDK produces the expected
rows. Both NovaCLR hosts consume the same caller DLL and unmodified rows.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


METHODS = ("Full", "Ranged", "Throws", "FromList", "NullList", "NullArray")
CALLER = r"""
using System;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.Globalization;

public static class Entry
{
    // Grow both stores while the outer operation still needs its source.
    private static int Allocate(int value)
    {
        int sum = 0;
        for (int i = 0; i < 80; ++i)
        {
            var other = new List<int>();
            other.Add(value + i);
            var frozen = ImmutableArray.Create<int>(value - i);
            sum = unchecked(sum * 31 + other[0] - frozen[0] + value);
        }
        GC.Collect();
        return sum;
    }

    private static int FailAtSeven(int value) => Allocate(value) / (value - 7);
    private static bool Match(int value)
    {
        Allocate(value);
        return value == 7;
    }

    public static int Full(int x)
    {
        var source = ImmutableArray.Create<int>(x, 4, 7, 9);
        var mapped = ImmutableArray.CreateRange(source, new Func<int, int>(Allocate));
        return unchecked(source[0] + source[2] + mapped[0] + 3 * mapped[1] + 5 * mapped[2] + 7 * mapped[3]);
    }

    public static int Ranged(int x)
    {
        var source = ImmutableArray.Create<int>(1, x, 7, 9);
        var mapped = ImmutableArray.CreateRange(source, 1, 2, new Func<int, int>(Allocate));
        return unchecked(source[1] + source[3] + 3 * mapped[0] + 5 * mapped[1]);
    }

    public static int Throws(int x)
    {
        var source = ImmutableArray.Create<int>(1, x, 7, 9);
        try { return ImmutableArray.CreateRange(source, new Func<int, int>(FailAtSeven))[0]; }
        catch (DivideByZeroException e) { return unchecked(e.HResult + source[1] + source[3]); }
    }

    public static int FromList(int x)
    {
        var source = ImmutableList.Create<int>(x).Add(1).Add(7).Add(9);
        return source.Exists(new Predicate<int>(Match)) ? source[0] + source.Count : 0;
    }

    public static int NullList(int x)
    {
        var source = new List<int>();
        try { return source.Exists(null) ? 1 : 0; }
        catch (ArgumentNullException e) { return e.HResult; }
    }

    public static int NullArray(int x)
    {
        var source = ImmutableArray.Create<int>(x);
        try { return ImmutableArray.CreateRange<int, int>(source, null)[0]; }
        catch (ArgumentNullException e) { return e.HResult; }
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Full, Ranged, Throws, FromList, NullList, NullArray];
        foreach (var method in methods)
            Console.WriteLine("Entry\t" + method.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
    }
}
"""


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller = build(out / "caller", "CallbackCaller", CALLER,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    rows = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=90)
    cases = out / "cases.tsv"
    cases.write_bytes(rows)
    fields = [line.split("\t") for line in rows.decode("utf-8").splitlines()]
    require(len(fields) == len(METHODS) and all(
        len(row) == 7 and row[:2] == ["Entry", name] for row, name in zip(fields, METHODS)), fields)

    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    (out / "inputs.sha256").write_text("".join(
        f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n"
        for path in [caller, *fx, cases, plain, audit]), encoding="utf-8")
    logs = []
    for host in (plain, audit):
        extra = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        result = subprocess.run([host, *args(fx), caller, cases, *extra], capture_output=True, timeout=180)
        log = result.stdout + result.stderr
        (out / (host.stem + ".log")).write_bytes(log)
        logs.append((result.returncode, log))
    require(logs[0] == logs[1], f"callback host results differ, see {out}")
    status, raw = logs[0]
    log = raw.decode("utf-8", "replace")
    expected = f"methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"
    require(status == 0 and expected in log and "sentinel overwritten" not in log, log)
    print("PASS .NET 10.0.14 collection callbacks on both hosts", expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
