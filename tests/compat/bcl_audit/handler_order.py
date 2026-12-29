"""Run ordinary C# filter-search and finally ordering cases against both hosts.

python -B tests/compat/bcl_audit/handler_order.py --hosts HOSTS --runtime FX --out NEW
FX is the .NET 10.0.14 implementation directory. Keep the fresh output for replay.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework

PROGRAM = r"""using System;

public static class Flow
{
    private static int path;
    private static int Mark(int digit)
    {
        path = 10 * path + digit;
        return digit;
    }

    private static int Leaf(int x)
    {
        try
        {
            Mark(1);
            if (x == -1) throw null;
            return checked(-x) / x;
        }
        finally { Mark(4); }
    }

    private static int Relay(int x)
    {
        try { return Leaf(x); }
        catch (ArithmeticException) when (Mark(2) == 2 && x == 0)
        {
            Mark(5);
            throw;
        }
        finally { Mark(6); }
    }

    public static int Search(int x)
    {
        path = 0;
        try { Relay(x); }
        catch (Exception) when (Mark(3) == 3 && x != -1) { Mark(7); }
        catch (NullReferenceException) { Mark(8); }
        finally { Mark(9); }
        return path;
    }

    public static int Replace(int x)
    {
        path = 0;
        try
        {
            try
            {
                Mark(1);
                if (x <= 0) throw null;
            }
            finally
            {
                Mark(4);
                if (x == 0) Mark(1 / x);
            }
        }
        catch (NullReferenceException) when (Mark(2) == 2) { Mark(5); }
        catch (DivideByZeroException) when (Mark(3) == 3) { Mark(6); }
        finally { Mark(9); }
        return path;
    }

    private static int Predicate(int x) => Mark(2) / (x + 1);

    public static int FaultingFilter(int x)
    {
        path = 0;
        Exception original = null;
        try { Leaf(x); }
        catch (Exception error) when ((original = error) != null && Predicate(x) > 0) { Mark(5); }
        catch (NullReferenceException error) { Mark(original == error ? 7 : 0); }
        catch (OverflowException error) { Mark(original == error ? 8 : 0); }
        finally { Mark(9); }
        return path;
    }

    private static void Write(string name, Converter<int, int> run)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Flow\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception("wrong runtime");
        Write(nameof(Search), Search);
        Write(nameof(Replace), Replace);
        Write(nameof(FaultingFilter), FaultingFilter);
        Write(nameof(Search), Search);
    }
}
"""

# Each digit identifies a side effect. Search must run filters before the
# intervening finally blocks. Only the rethrow starts the outer search after 5.
# Replace(0) starts a second search inside finally. FaultingFilter(-1)
# throws DivideByZeroException in the predicate and must catch the same
# NullReferenceException observed before the predicate invocation.
SEARCH = ("Search", [12453679, 1469, 134689, 1234679, 1469])
CASES = [SEARCH,
         ("Replace", [124369, 149, 12459, 12459, 149]),
         ("FaultingFilter", [12459, 149, 12479, 12489, 149]),
         SEARCH]


def run(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    app = build(out / "app", "HandlerOrder", PROGRAM,
                "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    table = out / "cases.tsv"
    table.write_bytes(oracle)
    rows = [row.split("\t") for row in oracle.decode().splitlines()]
    require(rows == [["Flow", name, *map(str, values)] for name, values in CASES], rows)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    files = (app, *fx, table, plain, audit)
    (out / "inputs.sha256").write_text("".join(
        f"{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.name}\n" for file in files),
        encoding="utf-8")
    results = []
    for host in (plain, audit):
        trace = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        result = subprocess.run([host, *args(fx), app, table, *trace],
                                capture_output=True, timeout=90)
        raw = result.stdout + result.stderr
        (out / f"{host.stem}.log").write_bytes(raw)
        results.append((result.returncode, raw.decode().splitlines()))
    require(results[0] == results[1], "hosts differ")
    expected = [f"PASS Flow::{name} 5" for name, _ in CASES]
    expected.append(f"NovaCLR priority methods={len(CASES)} rows={5 * len(CASES)} exceptions=0")
    require(results[0] == (0, expected), results[0])
    print("PASS both hosts: 20 handler-order rows each against .NET 10.0.14")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    opt = parser.parse_args()
    run(opt.hosts.resolve(), opt.runtime.resolve(), opt.out.resolve())

