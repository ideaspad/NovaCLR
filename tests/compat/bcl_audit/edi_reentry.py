"""Compare nested exception reuse, handler selection and EDI snapshots with .NET 10.

python -B tests/compat/bcl_audit/edi_reentry.py --hosts HOSTS --runtime FX --out NEW
Requires .NET SDK 10.0.403, runtime 10.0.14 and both Windows x64 hosts.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


SOURCE = r"""using System;
using System.Diagnostics;
using System.Runtime.ExceptionServices;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Retry
{
    private static int path;
    private static bool Mark(int n) { path = path * 10 + n; return true; }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Seed(Exception e) { throw e; }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Edi Save(Exception e)
    {
        try { Seed(e); }
        catch (Exception caught) { return Edi.Capture(caught); }
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Again(Exception e) { throw e; }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fire(Edi saved)
    {
        try { saved.Throw(); }
        finally { Mark(4); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Other(Edi saved)
    {
        try { saved.Throw(); }
        finally { Mark(5); }
    }

    private static int View(Exception e)
    {
        var trace = new StackTrace(e);
        var first = trace.GetFrame(0).GetMethod().Name;
        var last = trace.GetFrame(trace.FrameCount - 1).GetMethod().Name;
        return trace.FrameCount * 100 +
            (first == nameof(Seed) ? 10 : first == nameof(Again) ? 20 : 30) +
            (last == nameof(Compete) ? 1 : last == nameof(Replace) ? 2 : last == nameof(Reissue) ? 3 :
             last == nameof(Probe) ? 4 : last == nameof(Depth) ? 5 : last == nameof(Branch) ? 6 : 7);
    }

    // The inner throw may escape a filter, be handled and return false, or
    // be handled and select the filter. Both paths reuse the same instance.
    private static bool Probe(Edi saved, int x)
    {
        Mark(2);
        try
        {
            if (x < 0) Again(saved.SourceException);
            Other(saved);
        }
        catch (Exception e) when (Mark(3) && x != -1 && x != 1)
        {
            return e == saved.SourceException && x != 0;
        }
        finally { Mark(6); }
        return false;
    }

    public static int Compete(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try { Fire(saved); }
        catch (Exception e) when (Mark(1) && Probe(saved, x)) { return path * 1000 + View(e); }
        catch (Exception e) when (e == original && Mark(7)) { return path * 1000 + View(e); }
        return -1;
    }

    public static int Replace(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try
        {
            try { Fire(saved); }
            finally
            {
                if (x == 1) Again(original);
                else if (x == -1) Other(saved);
                else Probe(saved, x);
            }
        }
        catch (Exception e) when (e == original && Mark(1)) { return path * 1000 + View(e); }
        return -1;
    }

    public static int Reissue(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try
        {
            try { Fire(saved); }
            catch (Exception e)
            {
                if (e != original) return -2;
                Probe(saved, x);
                throw;
            }
        }
        catch (Exception e) when (e == original && Mark(1)) { return path * 1000 + View(e); }
        return -1;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Branch(Edi saved, int x)
    {
        try { Fire(saved); }
        catch (Exception e) when (e == saved.SourceException && Mark(1) && Probe(saved, x)) { throw; }
    }

    public static int Depth(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try { Branch(saved, x); }
        catch (Exception e) when (e == original && Mark(7)) { return path * 1000 + View(e); }
        return -1;
    }

    private static bool FromProbe(Exception e)
    {
        var trace = new StackTrace(e);
        return trace.GetFrame(trace.FrameCount - 1).GetMethod().Name == nameof(Probe);
    }

    public static int Choose(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try { Again(original); }
        catch (Exception e) when (e == original && Probe(saved, x)) { Mark(1); }
        catch (Exception e) when (e == original && FromProbe(e)) { Mark(7); }
        catch (Exception e) when (e == original && e.StackTrace.Contains(nameof(Other))) { Mark(8); }
        catch (Exception e) when (e == original) { Mark(9); }
        return path;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Repeat(Edi saved, int x)
    {
        try { Fire(saved); }
        catch (Exception e)
        {
            if (e != saved.SourceException) throw new ArgumentException();
            Probe(saved, x);
            throw;
        }
    }

    private static bool Above(Exception e)
    {
        var trace = new StackTrace(e);
        return trace.GetFrame(trace.FrameCount - 2).GetMethod().Name == nameof(Probe);
    }

    // The penultimate frame controls which handler runs. A rethrow of
    // the original search must respect a trace replaced by a nested catch.
    public static int Search(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try { Repeat(saved, x); }
        catch (Exception e) when (e == original && Above(e)) { Mark(7); }
        catch (Exception e) when (e == original && e.StackTrace.Contains(nameof(Repeat))) { Mark(8); }
        catch (Exception e) when (e == original) { Mark(9); }
        return path;
    }

    // A short interrupted search cannot truncate a longer redispatch.
    // Capture it again to check both the preserved prefix and the new suffix.
    public static int Replay(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        path = 0;
        try
        {
            try { Again(original); }
            catch (Exception e) when (Probe(saved, x) || e == original)
            {
                var latest = Edi.Capture(e);
                Fire(latest);
            }
        }
        catch (Exception e) when (e == original)
        {
            return path * 1000 + View(e);
        }
        return -1;
    }

    // Two exceptions of the same class must keep independent traces.
    public static int Unrelated(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        var second = Save(new InvalidOperationException());
        path = 0;
        try
        {
            try { Fire(saved); }
            catch (Exception e) when (e == second.SourceException && Mark(9)) { return -2; }
            catch (Exception e) when (e == original && Probe(second, x)) { throw; }
        }
        catch (Exception e) when (e == original && FromProbe(e)) { return -3; }
        catch (Exception e) when (e == original) { return path * 1000 + View(e); }
        return -1;
    }

    private static int mode;
    private static int armed;
    private static int before;

    // Capture and reuse the delivered object before its managed caller has
    // joined the first-pass search. Avoid recursively triggering the test.
    private static void Observe(object sender, FirstChanceExceptionEventArgs args)
    {
        if (armed == 0) return;
        armed = 0;
        var original = args.Exception;
        var saved = Edi.Capture(original);
        before = new StackTrace(original).FrameCount;
        if (mode == 0) return;
        try
        {
            if (mode < 0) Again(original);
            else Other(saved);
        }
        catch (Exception e) when (e == original && Mark(1))
        {
            Mark(2);
        }
    }

    public static int Notify(int x)
    {
        var saved = Save(new InvalidOperationException());
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        armed = 1;
        mode = x;
        path = 0;
        domain.FirstChanceException += observer;
        try { Fire(saved); }
        catch (Exception e) when (e == saved.SourceException && Mark(8))
        {
            return path * 10000 + before * 1000 + View(e);
        }
        finally { domain.FirstChanceException -= observer; }
        return -1;
    }

    private static void Write(string name, Converter<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Retry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(args, method)));
    }

    public static void Main()
    {
        Write(nameof(Compete), Compete);
        Write(nameof(Replace), Replace);
        Write(nameof(Reissue), Reissue);
        Write(nameof(Depth), Depth);
        Write(nameof(Choose), Choose);
        Write(nameof(Search), Search);
        Write(nameof(Replay), Replay);
        Write(nameof(Unrelated), Unrelated);
        Write(nameof(Notify), Notify);
    }
}"""


# Distinct digits encode the filter and cleanup order. For cases that call
# View, the last three digits encode frame count, first method and last method.
PATHS = {
    "Compete": [1235674514, 1235674611, 123674321, 12364224, 123564514],
    "Replace": [142356514, 141222, 1415512, 14236224, 142356514],
    "Reissue": [423561514, 423156613, 42316323, 42361224, 423561514],
    "Depth": [1235674615, 1235674715, 123674425, 123647325, 1235647615],
    "Choose": [23567, 23568, 2369, 2361, 23561],
    "Search": [423567, 423568, 42368, 42367, 423567],
    "Replay": [23564817, 2356617, 236327, 2364527, 23564817],
    "Unrelated": [23564517, 23564517, 2364517, 2364517, 23564517],
    "Notify": [843517, 152843817, 12843427, 12843427, 152843817],
}


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    config = "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>"
    app = build(out / "app", "RetryApp", SOURCE, config)
    cases = out / "oracle.tsv"
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    cases.write_bytes(oracle)
    rows = [["Retry", name, *map(str, row)] for name, row in PATHS.items()]
    require([line.split("\t") for line in oracle.decode().splitlines()] == rows, oracle)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    inputs = [app, cases, *fx, plain, audit]
    digests = {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{digest}  {path.name}\n" for path, digest in digests.items()), encoding="utf-8")
    results = []
    for host in (plain, audit):
        trace = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        result = subprocess.run([host, *args(fx), app, cases, *trace], capture_output=True, timeout=120)
        log = result.stdout + result.stderr
        (out / f"{host.stem}.log").write_bytes(log)
        results.append((result.returncode, log.decode().splitlines()))
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == d for p, d in digests.items()), "input drift")
    want = [f"PASS Retry::{name} 5" for name in PATHS]
    want.append(f"NovaCLR priority methods={len(PATHS)} rows={5 * len(PATHS)} exceptions=0")
    require(results == [(0, want)] * 2, results)
    print(f"PASS both hosts: {len(PATHS)} methods, {5 * len(PATHS)} nested exception reuse rows each")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
