"""Compare managed EDI arguments, nested filter searches and captured frames with .NET 10."""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


SOURCE = r"""
using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Dispatch
{
    private static int path;
    private static bool Mark(int digit)
    {
        path = path * 10 + digit;
        return true;
    }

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
    private static Edi Relay(Edi saved, int x)
    {
        GC.Collect();
        return x == 0 ? null : saved;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fire(Edi saved)
    {
        try { saved.Throw(); }
        finally { Mark(4); }
    }

    public static int RoundTrip(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        var next = Relay(saved, x);
        path = 0;
        if (x != 0 && (next != saved || next.SourceException != original)) return -1;
        try { Fire(next); }
        catch (NullReferenceException) { Mark(5); }
        catch (InvalidOperationException e) when (e == original && Mark(1))
        {
            Mark(e.TargetSite.Name == nameof(Seed) && e.StackTrace.Contains(nameof(Save)) ? 2 : 8);
        }
        finally { Mark(9); }
        return path;
    }

    private static bool Decide(Edi second, int x)
    {
        try { second.Throw(); }
        catch (DivideByZeroException e) when (e == second.SourceException && Mark(2) && x < 0)
        {
            Mark(3);
            return x == -1;
        }
        finally { Mark(5); }
        return false;
    }

    public static int Nested(int x)
    {
        var original = new InvalidOperationException();
        var first = Save(original);
        var second = Relay(Save(new DivideByZeroException()), x);
        path = 0;
        try { Fire(first); }
        catch (InvalidOperationException e) when (e == original && Mark(1) && Decide(second, x)) { Mark(8); }
        catch (InvalidOperationException e) when (e == original && Mark(6)) { Mark(7); }
        finally { Mark(9); }
        return path;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Edi Resave(Edi saved)
    {
        try { Fire(saved); }
        catch (Exception e) { return Edi.Capture(e); }
        return null;
    }

    public static int History(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        var next = x < 0 ? Resave(saved) : saved;
        if (x == -1) next = Resave(next);
        path = 0;
        try { Fire(next); }
        catch (Exception e) when (e == original && Mark(1))
        {
            var trace = new StackTrace(e);
            Mark(trace.FrameCount);
            Mark(trace.GetFrame(0).GetMethod().Name == nameof(Seed) ? 2 : 8);
            Mark(trace.GetFrame(trace.FrameCount - 1).GetMethod().Name == nameof(History) ? 3 : 7);
            if (trace.GetFrame(2).GetMethod().Name != nameof(Edi.Throw)) return -1;
            if (new StackTrace(e, 3).GetFrame(0).GetMethod().Name != nameof(Fire)) return -2;
            if (e.StackTrace.Contains("ExceptionDispatchInfo.Throw(")) return -3;
        }
        finally { Mark(9); }
        return path;
    }

    public static int Retained(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        var next = x < 0 ? Resave(saved) : saved;
        if (x == -1) next = Resave(next);
        path = 0;
        try { Fire(next); }
        catch (Exception e) when (e == original && Mark(1))
        {
            var trace = new StackTrace(e);
            var skipped = new StackTrace(e, 1);
            Mark(trace.GetFrame(0).GetMethod().Name == nameof(Seed) ? 2 : 8);
            Mark(skipped.GetFrame(0).GetMethod().Name == nameof(Save) ? 3 : 8);
            Mark(trace.GetFrame(trace.FrameCount - 1).GetMethod().Name == nameof(Retained) ? 5 : 8);
            Mark(e.StackTrace.Contains("Fire(ExceptionDispatchInfo saved)") ? 6 : 8);
        }
        finally { Mark(9); }
        return path;
    }

    public static int Replace(int x)
    {
        var original = new InvalidOperationException();
        var other = new DivideByZeroException();
        var first = Save(original);
        var second = Save(other);
        path = 0;
        try
        {
            try { Fire(first); }
            finally
            {
                Mark(2);
                if (x <= 0) Fire(second);
            }
        }
        catch (InvalidOperationException e) when (e == original && Mark(1)) { Mark(5); }
        catch (DivideByZeroException e) when (e == other && Mark(3)) { Mark(6); }
        finally { Mark(9); }
        return path;
    }

    public static int Replay(int x)
    {
        var source = new InvalidOperationException();
        var saved = Save(source);
        path = 0;
        try
        {
            try { Fire(saved); }
            catch (InvalidOperationException e) when (e == source && Mark(1))
            {
                if (x < 0) throw;
                if (x == 0) throw source;
                Fire(saved);
            }
        }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            Mark(trace.GetFrame(0).GetMethod().Name == nameof(Seed) ? 2 : 3);
            Mark(e == source ? 5 : 8);
        }
        finally { Mark(9); }
        return path;
    }

    private static int writes;
    private static Edi stored;
    private static void Alias(ref Edi slot) { slot = null; }

    public static int Read(int x) => writes;

    public static int Field(int x)
    {
        writes++;
        stored = Save(new InvalidOperationException());
        return stored == null ? -1 : x;
    }

    public static int ByRef(int x)
    {
        writes++;
        var slot = Save(new InvalidOperationException());
        Alias(ref slot);
        return slot == null ? x : -1;
    }

    public static int BuiltinOffset(int x)
    {
        var saved = Save(new InvalidOperationException());
        try { Fire(saved); }
        catch (Exception caught)
        {
            var frame = new StackTrace(caught).GetFrame(2);
            if (frame.GetMethod().Name != nameof(Edi.Throw)) return -2;
            var offset = frame.GetILOffset();
            if (frame.HasILOffset() != (offset != -1)) return -3;
            return offset;
        }
        return -4;
    }

    private static void Write(string name, Converter<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Dispatch\t" + name + "\t" + string.Join("\t", Array.ConvertAll(args, method)));
    }

    public static void Main()
    {
        Write(nameof(RoundTrip), RoundTrip);
        Write(nameof(Nested), Nested);
        Write(nameof(Retained), Retained);
        Write(nameof(Replace), Replace);
        Write(nameof(Replay), Replay);
        Write(nameof(History), History);
        Write(nameof(Read), Read);
        Write(nameof(Field), Field);
        Write(nameof(ByRef), ByRef);
        Write(nameof(Read), Read);
        Write(nameof(BuiltinOffset), BuiltinOffset);
    }
}

"""


PATHS = {
    "RoundTrip": [459, 1429, 1429, 1429, 1429],
    "Nested": [156479, 1256479, 1235489, 12356479, 1256479],
    "Retained": [1423569] * 5,
    "Replace": [1423469, 14259, 1423469, 1423469, 14259],
    "Replay": [14359, 144259, 14259, 14259, 144259],
    "History": [145239, 145239, 151239, 148239, 145239],
}
INPUTS = [0, 1, -1, -2147483648, 2147483647]
REFUSALS = {
    "Field": "0x06000010 IL_0016: unsupported type outside a local slot",
    "ByRef": "0x06000011 IL_0019: unsupported element type",
}


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    config = "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>"
    app = build(out / "app", "DispatchFrames", SOURCE, config)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    (out / "oracle.tsv").write_bytes(oracle)
    lines = oracle.splitlines(keepends=True)
    # The JIT maps an expression. The interpreter records the throw
    # instruction. Keep the raw reference row and compare both positions.
    offsets = out / "offsets.tsv"
    offsets.write_bytes(lines.pop())
    owner, method, *offset_values = offsets.read_text(encoding="utf-8").strip().split("\t")
    require((owner, method) == ("Dispatch", "BuiltinOffset") and len(offset_values) == len(INPUTS)
            and all(int(v) >= 0 for v in offset_values), offset_values)
    reads = [("Read", [0] * 5), ("Field", INPUTS), ("ByRef", INPUTS), ("Read", [10] * 5)]
    expected = [["Dispatch", name, *map(str, row)] for name, row in [*PATHS.items(), *reads]]
    require([line.decode().strip().split("\t") for line in lines] == expected, oracle)
    positive = out / "positive.tsv"
    positive.write_bytes(b"".join(lines[:len(PATHS)]))
    # Unsupported slots must be rejected before executing writes++. Use the
    # original zero-state read again, then replay a known-good nested search.
    negative = out / "refusals.tsv"
    negative.write_bytes(b"".join([*lines[-4:-1], lines[-4], lines[1]]))
    missing = out / "missing.tsv"
    missing.write_bytes(lines[list(PATHS).index("History")])
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    inputs = [app, positive, negative, missing, offsets, *fx, plain, audit]
    digests = {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{digest}  {path.name}\n" for path, digest in digests.items()), encoding="utf-8")
    good = [f"PASS Dispatch::{name} 5" for name in PATHS]
    good.append(f"NovaCLR priority methods={len(PATHS)} rows={5 * len(PATHS)} exceptions=0")
    refused = ["PASS Dispatch::Read 5"] * 2 + ["PASS Dispatch::Nested 5",
                                               "NovaCLR priority methods=5 rows=25 exceptions=0"]
    for name, reason in REFUSALS.items():
        for x in INPUTS:
            sentinel = 2147483647 if x == -2147483648 else -2147483648
            refused.append(f"Dispatch::{name} input={x} expected={x} actual={sentinel} status=5")
            refused.append(f"  invoke: {reason} [DispatchFrames.dll!Dispatch.{name}]")
    # Without a loaded CoreLib there is no MethodDef to project.
    unavailable = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
    for x, expected_value in zip(INPUTS, PATHS["History"]):
        unavailable.append(f"Dispatch::History input={x} expected={expected_value} actual=-2147483648 status=5")
        unavailable.append("  invoke: 0x0600000A IL_0058: dispatch diagnostic requires loaded CoreLib "
                           "[DispatchFrames.dll!Dispatch.History]")
    instance = bytes.fromhex("027BD8150004027CD91500046FA1050006027BD81500047A")
    require(fx[1].read_bytes().count(instance) == 1, "unexpected Throw() body")
    il = len(instance) - 1
    mapped = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
    for x, value in zip(INPUTS, offset_values):
        mapped.append(f"Dispatch::BuiltinOffset input={x} expected={value} actual={il} status=0")
    for cases, code, want in [(positive, 0, good), (negative, 1, refused),
                              (missing, 1, unavailable), (offsets, 1, mapped)]:
        loads = [] if cases == missing else args(fx)
        for host in (plain, audit):
            stem = cases.stem
            trace = [out / f"{stem}.dispatch.tsv", out / f"{stem}.managed.tsv"] if host == audit else []
            result = subprocess.run([host, *loads, app, cases, *trace], capture_output=True, timeout=90)
            log = result.stdout + result.stderr
            (out / f"{stem}.{host.stem}.log").write_bytes(log)
            require(result.returncode == code and log.decode().splitlines() == want, (result.returncode, log))
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == d for p, d in digests.items()), "input drift")
    print("PASS both hosts: 30 EDI comparisons, 15 refusals and 15 state/recovery checks each")
    print("Known difference: 5 Throw() instruction offsets differ from JIT expression positions.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
