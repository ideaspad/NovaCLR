"""TASK-030. Compare exception reuse during filter search and cleanup.

python -B tests/compat/bcl_audit/filter_reentry.py --hosts HOSTS --runtime FX --out NEW
Requires .NET SDK 10.0.403, runtime 10.0.14 and both Windows x64 hosts.
Exits nonzero on unexpected oracle paths, modified inputs or a host mismatch.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


SOURCE = r"""using System;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;

public static class Reentry
{
    private static int path;
    private static int count;

    private static bool Mark(int digit)
    {
        path = 10 * path + digit;
        return true;
    }

    private static void Observe(object sender, FirstChanceExceptionEventArgs args)
    {
        count++;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Leaf(Exception error)
    {
        try { throw error; }
        finally { Mark(3); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Probe(Exception error)
    {
        try { throw error; }
        finally { Mark(2); }
    }

    private static int Site(Exception e)
    {
        string name = e.TargetSite.Name;
        return name == nameof(Leaf) ? 1 : name == nameof(Probe) ? 2 : 3;
    }

    // Site and frames are deliberately separate. On a reused exception,
    // a previously read TargetSite need not be the top of the current trace.
    private static int Stamp(Exception e)
    {
        string trace = e.StackTrace;
        return Site(e) * 10 + (trace.Contains(nameof(Leaf)) ? 1 : 0) +
               (trace.Contains(nameof(Probe)) ? 2 : 0) +
               (trace.Contains(nameof(Guard)) ? 4 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Guard(int x, Exception original, bool inspect)
    {
        try { Leaf(original); }
        catch (Exception e) when (Mark(inspect ? Site(e) : 1) &&
            (x == 0 ? throw original : x == -1 ? Probe(e) :
             x == int.MinValue ? Probe(new InvalidOperationException()) : x == 1))
        {
            Mark(4);
            throw;
        }
        finally { Mark(5); }
    }

    private static int Run(int x, bool inspect)
    {
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        var original = new InvalidOperationException();
        path = count = 0;
        domain.FirstChanceException += observer;
        try { Guard(x, original, inspect); }
        catch (InvalidOperationException e) when (e == original && Mark(6))
        {
            Mark(7);
            return path * 1000 + count * 100 + Stamp(e);
        }
        finally { domain.FirstChanceException -= observer; }
        return -1;
    }

    // Identical control flow, with and without reading TargetSite in the
    // first filter. The next filter executes before Leaf and Guard unwind.
    public static int Untouched(int x) => Run(x, false);
    public static int Inspected(int x) => Run(x, true);

    public static int Cleanup(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        var original = new InvalidOperationException();
        path = count = 0;
        domain.FirstChanceException += observer;
        try
        {
            try { Leaf(original); }
            finally
            {
                Mark(4);
                if (x == 0) throw original;
                if (x == 1) Probe(original);
                if (x == -1) Probe(new InvalidOperationException());
                if (x == int.MinValue) throw new InvalidOperationException();
            }
        }
        catch (InvalidOperationException e) when (Mark(Site(e)))
        {
            Mark(e == original ? 7 : 8);
            return path * 1000 + count * 100 + Stamp(e);
        }
        finally { domain.FirstChanceException -= observer; }
        return -1;
    }

    public static int SelectCleanup(int x)
    {
        var original = new InvalidOperationException();
        path = 0;
        try
        {
            try { Leaf(original); }
            finally
            {
                Mark(4);
                if (x == 0) throw original;
                if (x == 1) Probe(original);
                if (x < 0) Probe(new InvalidOperationException());
            }
        }
        // A replacement starts a second search before Probe's finally.
        // Reusing the original keeps the site observed by the first filter.
        catch (Exception e) when (Mark(Site(e)) && Site(e) == 1) { Mark(5); }
        catch (Exception e) when (Mark(6) && e != original) { Mark(7); }
        catch (Exception) { Mark(8); }
        finally { Mark(9); }
        return path;
    }

    public static int Dispatch(int x)
    {
        var original = new InvalidOperationException();
        if (original.TargetSite != null) return -1;
        path = 0;
        try
        {
            try { Leaf(original); }
            catch (InvalidOperationException first) when (Mark(x == -1 ? Site(first) : 9))
            {
                if (x == 1) throw;
                if (x == int.MaxValue) throw original;
                if (x == 0) ExceptionDispatchInfo.Throw(first);
                ExceptionDispatchInfo.Capture(first).Throw();
            }
            finally { Mark(4); }
        }
        catch (InvalidOperationException second) when (Mark(Site(second)))
        {
            Mark(second == original ? 5 : 8);
            return path * 100 + Stamp(second);
        }
        return -2;
    }

    // Capture does not read TargetSite. An intervening throw may fix a
    // different site before the captured trace is restored.
    public static int Restore(int x)
    {
        var original = new InvalidOperationException();
        path = 0;
        ExceptionDispatchInfo dispatch = null;
        try { Leaf(original); }
        catch (Exception first) { dispatch = ExceptionDispatchInfo.Capture(first); }
        try
        {
            if (x != 0)
            {
                try { Probe(original); }
                catch (Exception replay) { Mark(x < 0 ? Site(replay) : 4); }
            }
            try { dispatch.Throw(); }
            finally { Mark(5); }
        }
        catch (InvalidOperationException e) when (Mark(Site(e)))
        {
            Mark(e == original ? 6 : 7);
            return path * 100 + Stamp(e);
        }
        return -1;
    }

    public static int AfterDispatch(int x)
    {
        var original = new InvalidOperationException();
        path = 0;
        try
        {
            try { Leaf(original); }
            catch (Exception first)
            {
                if (x == int.MaxValue) Mark(Site(first));
                ExceptionDispatchInfo.Throw(first);
            }
        }
        catch (InvalidOperationException second)
        {
            Mark(x < 0 ? Site(second) : 4);
            try { Probe(original); }
            catch (Exception last) when (Mark(Site(last)))
            {
                Mark(last == original ? 6 : 7);
                return path * 100 + Stamp(last);
            }
        }
        return -1;
    }

    // A later direct throw drops the local dispatch history. The remote
    // prefix supplied by the application survives both transitions.
    public static int Remote(int x)
    {
        var original = new InvalidOperationException();
        if (x >= 0) ExceptionDispatchInfo.SetRemoteStackTrace(original, "remote-context");
        path = 0;
        try
        {
            try { Leaf(original); }
            catch (Exception first) { ExceptionDispatchInfo.Throw(first); }
        }
        catch (InvalidOperationException second)
        {
            Mark(x == 0 ? Site(second) : 4);
            try { Probe(original); }
            catch (Exception last) when (Mark(Site(last)))
            {
                Mark(last.StackTrace.Contains("remote-context") ? 6 : 7);
                return path * 100 + Stamp(last);
            }
        }
        return -1;
    }

    public static int BeforeThrow(int x)
    {
        var original = new InvalidOperationException();
        var dispatch = ExceptionDispatchInfo.Capture(original);
        if (original.TargetSite != null || dispatch.SourceException != original) return -1;
        path = 0;
        if (x != 0)
        {
            try { Leaf(original); }
            catch (Exception first) { Mark(x < 0 ? Site(first) : 4); }
        }
        try { dispatch.Throw(); }
        catch (Exception e) when (Mark(Site(e))) { return path * 100 + Stamp(e); }
        return -2;
    }

    private static void Write(string name, Converter<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Reentry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(args, method)));
    }

    public static void Main()
    {
        Write(nameof(Untouched), Untouched);
        Write(nameof(Inspected), Inspected);
        Write(nameof(Cleanup), Cleanup);
        Write(nameof(SelectCleanup), SelectCleanup);
        Write(nameof(Dispatch), Dispatch);
        Write(nameof(Restore), Restore);
        Write(nameof(AfterDispatch), AfterDispatch);
        Write(nameof(Remote), Remote);
        Write(nameof(BeforeThrow), BeforeThrow);
    }
}
"""


# Independently pin the search path, event count, site and visible frames.
# Only the Microsoft runtime writes the unmodified TSV consumed by NovaCLR.
PATHS = {
    "Untouched": [16357234, 134657215, 126357226, 126357215, 16357115],
    "Inspected": [16357214, 134657215, 126357216, 126357215, 16357115],
    "Cleanup": [13417210, 134127212, 134228222, 13438230, 1347111],
    "SelectCleanup": [134159, 1341259, 13426279, 13426279, 13459],
    "Dispatch": [9314511, 9314511, 1314511, 9314511, 9334530],
    "Restore": [315611, 32415611, 32225621, 32225621, 32415611],
    "AfterDispatch": [3422622, 3422622, 3112612, 3112612, 31412612],
    "Remote": [3112612, 3422622, 3422722, 3422722, 3422622],
    "BeforeThrow": [330, 34330, 31110, 31110, 34330],
}


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    config = "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>"
    app = build(out / "app", "FilterReentry", SOURCE, config)
    cases = out / "oracle.tsv"
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    cases.write_bytes(oracle)
    expected = [["Reentry", name, *map(str, row)] for name, row in PATHS.items()]
    require([line.split("\t") for line in oracle.decode().splitlines()] == expected, oracle)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    inputs = [app, cases, *fx, plain, audit]
    digests = {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{digest}  {path.name}\n" for path, digest in digests.items()), encoding="utf-8")
    results = []
    for host in (plain, audit):
        trace = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        result = subprocess.run([host, *args(fx), app, cases, *trace], capture_output=True, timeout=90)
        log = result.stdout + result.stderr
        (out / f"{host.stem}.log").write_bytes(log)
        results.append((result.returncode, log.decode().splitlines()))
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == d for p, d in digests.items()), "input drift")
    want = [f"PASS Reentry::{name} 5" for name in PATHS]
    want.append(f"NovaCLR priority methods={len(PATHS)} rows={5 * len(PATHS)} exceptions=0")
    require(results == [(0, want)] * 2, results)
    print(f"PASS both hosts: {len(PATHS)} methods, {5 * len(PATHS)} exception reuse rows each")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
