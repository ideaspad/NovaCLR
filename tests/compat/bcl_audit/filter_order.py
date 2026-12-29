"""TASK-030. Compare first-pass search, filter faults and cleanup order on .NET 10.0.14.

Run with SDK 10.0.403 and the Windows x64 plain and audit hosts:
python -B tests/compat/bcl_audit/filter_order.py --hosts HOSTS --runtime FX --out NEW
Exits nonzero on an unexpected oracle path or any host mismatch.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


SOURCE = r"""using System;
using System.Runtime.ExceptionServices;
public static class Entry
{
    // Every event appends a nonzero digit, including those in rejected filters.
    private static int order;
    private static bool Mark(int digit)
    {
        order = order * 10 + digit;
        return true;
    }

    private static bool Predicate(int x)
    {
        try
        {
            Mark(2);
            if (x < 0) throw new DivideByZeroException();
            return x == 1;
        }
        catch (DivideByZeroException) when (Mark(3) && x == -1)
        {
            Mark(4);
            throw;
        }
        finally { Mark(5); }
    }

    private static void Inner(int x)
    {
        try
        {
            if (x != 0) throw null;
        }
        catch (DivideByZeroException) when (Mark(9)) { Mark(9); }
        catch (NullReferenceException) when (Mark(1) && Predicate(x)) { Mark(6); }
        finally { Mark(7); }
    }

    public static int Nested(int x)
    {
        order = 0;
        try { Inner(x); }
        catch (DivideByZeroException) { Mark(9); }
        catch (NullReferenceException) when (Mark(6) && x != -1) { Mark(8); }
        catch (NullReferenceException) { Mark(1); }
        finally { Mark(9); }
        return order;
    }

    public static int Siblings(int x)
    {
        int path = 0;
        Exception original = null;
        try
        {
            try { throw null; }
            catch (NullReferenceException e) when ((original = e) != null &&
                (path = path * 10 + 1) / x > 0)
            {
                path = path * 10 + 2;
                throw;
            }
            catch (NullReferenceException e) when (e == original &&
                (path = path * 10 + 3) > 0 && x < 0)
            {
                path = path * 10 + 4;
            }
            finally { path = path * 10 + 5; }
        }
        catch (NullReferenceException e) when (e == original && (path = path * 10 + 6) > 0)
        {
            path = path * 10 + 7;
        }
        finally { path = path * 10 + 8; }
        return path;
    }

    public static int Replaced(int x)
    {
        order = 0;
        try
        {
            try { throw null; }
            finally
            {
                Mark(2);
                try
                {
                    if (x != 0) throw new DivideByZeroException();
                }
                catch (DivideByZeroException) when (Mark(3) && x < 0) { Mark(4); }
                finally { Mark(5); }
            }
        }
        catch (NullReferenceException) when (Mark(1)) { Mark(7); }
        catch (DivideByZeroException) when (Mark(6)) { Mark(8); }
        finally { Mark(9); }
        return order;
    }

    // First-chance events make faults observable even when the filter
    // swallows them. The search for the original exception must continue.
    private static void Observe(object sender, FirstChanceExceptionEventArgs args)
    {
        Mark(args.Exception is NullReferenceException ? 1 :
             args.Exception is DivideByZeroException ? 2 :
             args.Exception is OverflowException ? 3 :
             args.Exception is InvalidOperationException ? 4 : 9);
    }

    private static bool Divide(int x) => 1 / checked(-x) > 0;

    private static int Watch(int x, int mode)
    {
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        var original = new NullReferenceException();
        order = 0;
        domain.FirstChanceException += observer;
        try
        {
            try { throw original; }
            catch (Exception e) when (e == original && Mark(5) &&
                (mode == 0 ? 1 / checked(-x) > 0 :
                 mode == 1 ? Divide(x) :
                 x == 0 ? throw new InvalidOperationException() :
                 x < 0 ? throw null : x == 1))
            {
                Mark(6);
            }
            catch (NullReferenceException e) when (e == original && Mark(7)) { Mark(8); }
            finally { Mark(9); }
        }
        finally { domain.FirstChanceException -= observer; }
        return order;
    }

    public static int Arithmetic(int x) => Watch(x, 0);
    public static int ThroughCall(int x) => Watch(x, 1);
    public static int Explicit(int x) => Watch(x, 2);

    public static int DuringUnwind(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        var original = new NullReferenceException();
        order = 0;
        domain.FirstChanceException += observer;
        try
        {
            try
            {
                try { throw original; }
                finally
                {
                    Mark(6);
                    if (x <= 0) throw new InvalidOperationException();
                }
            }
            catch (NullReferenceException e) when (e == original && Mark(5)) { Mark(7); }
            catch (InvalidOperationException) when (1 / checked(-x) > 0)
            {
                Mark(8);
            }
            catch (InvalidOperationException) { Mark(5); }
            finally { Mark(9); }
        }
        finally { domain.FirstChanceException -= observer; }
        return order;
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static void Leaf()
    {
        throw null;
    }

    private static void ObserveSite(object sender, FirstChanceExceptionEventArgs args)
    {
        var error = args.Exception;
        Mark(error is NullReferenceException ? 1 :
             error.TargetSite != null && error.TargetSite.Name == nameof(Site) ? 2 : 3);
        // At notification the caller of Check has not yet been searched.
        // Once the filter rejects the fault its owner appears in the trace.
        var trace = error.StackTrace;
        Mark(trace == null || trace.Contains(nameof(HelperSite)) ? 9 :
             trace.Contains(nameof(Leaf)) ? 4 : 5);
    }

    public static int Site(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(ObserveSite);
        var secondary = new InvalidOperationException();
        order = 0;
        domain.FirstChanceException += observer;
        try
        {
            try { Leaf(); }
            catch (NullReferenceException) when (x < 0 ? throw secondary : 1 / x > 0)
            {
                Mark(6);
            }
            catch (NullReferenceException) { Mark(7); }
            finally { Mark(8); }
        }
        finally { domain.FirstChanceException -= observer; }
        if (x < 0)
        {
            Mark(secondary.TargetSite != null && secondary.TargetSite.Name == nameof(Site) ? 2 : 9);
        }
        return order;
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static bool Check(int x, InvalidOperationException secondary)
    {
        return x < 0 ? throw secondary : 1 / x > 0;
    }

    public static int HelperSite(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(ObserveSite);
        var secondary = new InvalidOperationException();
        order = 0;
        domain.FirstChanceException += observer;
        try
        {
            try { Leaf(); }
            catch (NullReferenceException) when (Check(x, secondary)) { Mark(6); }
            catch (NullReferenceException) { Mark(7); }
            finally { Mark(8); }
        }
        finally { domain.FirstChanceException -= observer; }
        if (x < 0)
        {
            Mark(secondary.TargetSite.Name == nameof(Check) ? 2 : 9);
            Mark(secondary.StackTrace.Contains(nameof(HelperSite)) ? 3 : 4);
            Mark(secondary.StackTrace.Contains(nameof(Leaf)) ? 5 : 6);
        }
        return order;
    }

    // On the first search pass each predicate sees only the frames that
    // have already been visited, even if a previous predicate faulted.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static void Middle(int x)
    {
        try { Leaf(); }
        catch (NullReferenceException e) when (
            Mark(e.StackTrace.Contains(nameof(Leaf)) && e.StackTrace.Contains(nameof(Middle)) &&
                 !e.StackTrace.Contains(nameof(SearchFrames)) ? 1 : 9) && 1 / x > 0)
        {
            Mark(2);
        }
        finally { Mark(3); }
    }

    public static int SearchFrames(int x)
    {
        order = 0;
        try { Middle(x); }
        catch (NullReferenceException e) when (
            Mark(e.StackTrace.Contains(nameof(Middle)) && e.StackTrace.Contains(nameof(SearchFrames)) ? 4 : 9))
        {
            Mark(5);
        }
        finally { Mark(6); }
        return order;
    }

    private static void Write(string name, Converter<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(args, method)));
    }

    public static void Main()
    {
        Write(nameof(Nested), Nested);
        Write(nameof(Siblings), Siblings);
        Write(nameof(Replaced), Replaced);
        Write(nameof(Arithmetic), Arithmetic);
        Write(nameof(ThroughCall), ThroughCall);
        Write(nameof(Explicit), Explicit);
        Write(nameof(DuringUnwind), DuringUnwind);
        Write(nameof(Site), Site);
        Write(nameof(HelperSite), HelperSite);
        Write(nameof(SearchFrames), SearchFrames);
    }
}
"""

# Guard oracle coverage separately. Both hosts consume the SDK's unchanged TSV.
PATHS = {
    "Nested": [79, 125679, 123456719, 12356789, 1256789],
    "Siblings": [136578, 126578, 13458, 13458, 136578],
    "Replaced": [12579, 1236589, 1234579, 1234579, 1236589],
    # Faults in the same expression and in a helper produce one event each.
    # DuringUnwind starts a new search for the finally's replacement fault.
    "Arithmetic": [152789, 15789, 1569, 153789, 15789],
    "ThroughCall": [152789, 15789, 1569, 153789, 15789],
    "Explicit": [154789, 1569, 151789, 151789, 15789],
    "DuringUnwind": [1564259, 15679, 156489, 1564359, 15679],
    # The secondary never includes the suspended Leaf. A direct throw belongs
    # to Site. A helper throw retains Check followed by the filter owner.
    "Site": [142578, 1468, 1425782, 1425782, 1478],
    "HelperSite": [143578, 1468, 143578236, 143578236, 1478],
    "SearchFrames": [14356, 1236, 14356, 14356, 14356],
}


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>"
    dll = build(out / "app", "FilterOrder", SOURCE, project)
    cases = out / "oracle.tsv"
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=60)
    cases.write_bytes(oracle)
    expected = [["Entry", name, *map(str, values)] for name, values in PATHS.items()]
    require([line.split("\t") for line in oracle.decode().splitlines()] == expected, oracle)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    inputs = [dll, cases, *fx, plain, audit]
    digests = {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{digest}  {path.name}\n" for path, digest in digests.items()), encoding="utf-8")
    results = []
    for host in (plain, audit):
        trace = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        result = subprocess.run([host, *args(fx), dll, cases, *trace], capture_output=True, timeout=90)
        log = result.stdout + result.stderr
        (out / f"{host.stem}.log").write_bytes(log)
        results.append((result.returncode, log.decode().splitlines()))
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == d for p, d in digests.items()), "input drift")
    want = [f"PASS Entry::{name} 5" for name in PATHS]
    want.append(f"NovaCLR priority methods={len(PATHS)} rows={5 * len(PATHS)} exceptions=0")
    require(results == [(0, want)] * 2, results)
    print(f"PASS both hosts: {len(PATHS)} methods, {5 * len(PATHS)} filter and unwind cases each")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
