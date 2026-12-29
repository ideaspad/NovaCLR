"""Compare ExceptionDispatchInfo origins with .NET 10.0.14, including first chance.

Run with --hosts <priority host directory> --runtime <10.0.14> --out <new directory>.
Requires SDK 10.0.403 and runtime 10.0.14. Nonzero exit means build, reference or host drift.
The two offset probes compare executed IL instructions to JIT expression positions.
"""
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

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fire(Edi saved) { saved.Throw(); }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Seed(Exception e) { throw e; }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Edi Save(Exception e)
    {
        try { Seed(e); }
        catch (Exception caught) { return Edi.Capture(caught); }
        return null;
    }

    private static int Site(Exception e)
    {
        if (e.TargetSite == null) return 0;
        string name = e.TargetSite.Name;
        return name == nameof(Edi.Throw) ? 1 : name == nameof(Seed) ? 2 : 3;
    }

    private static int Source(Exception e)
    {
        if (e.Source == null) return 0;
        return e.Source == "System.Private.CoreLib" ? 1 : e.Source == "OriginApp" ? 2 : 3;
    }

    private static int Read(Exception e)
    {
        var trace = new StackTrace(e);
        int equal = trace.GetFrame(0).GetMethod().MetadataToken == e.TargetSite.MetadataToken ? 1 : 2;
        return Site(e) * 1000 + Source(e) * 100 + equal * 10 + trace.FrameCount;
    }

    public static int Fresh(int x)
    {
        var e = new InvalidOperationException();
        if (x == 0 && (Site(e) != 0 || Source(e) != 0)) return -1;
        if (x == -1) e.Source = "explicit";
        if (x == 1) Edi.SetRemoteStackTrace(e, "remote");
        var dispatch = x == int.MaxValue ? Save(e) : Edi.Capture(e);
        try { Fire(dispatch); }
        catch (Exception caught) when (caught == e && Site(caught) == 1)
        {
            if (e.StackTrace.Contains("ExceptionDispatchInfo.Throw(")) return -2;
            return Read(caught);
        }
        catch (Exception caught) when (caught == e) { return -Read(caught); }
        return -3;
    }

    public static int Again(int x)
    {
        var e = new InvalidOperationException();
        var dispatch = Edi.Capture(e);
        try
        {
            try { Fire(dispatch); }
            catch (Exception caught)
            {
                if (x == 1 || x == int.MinValue) Site(caught);
                if (x == -1 || x == int.MinValue) Source(caught);
                if (x == int.MaxValue) throw;
                Seed(caught);
            }
        }
        catch (Exception caught) when (caught == e) { return Read(caught); }
        return -1;
    }

    public static int Restore(int x)
    {
        var e = new InvalidOperationException();
        var saved = Edi.Capture(e);
        try { Fire(saved); }
        catch (Exception caught) { saved = Edi.Capture(caught); }
        if (x != 0)
        {
            try { Seed(e); }
            catch (Exception current)
            {
                if (x < 0) Site(current);
                if (x == 1 || x == int.MinValue) Source(current);
            }
        }
        try { Fire(saved); }
        catch (Exception observed) when (observed == e) { return Read(observed); }
        return -1;
    }

    private static int stamp;

    private static void Observe(object sender, FirstChanceExceptionEventArgs args)
    {
        stamp = new StackTrace(args.Exception).FrameCount * 100 + Site(args.Exception) * 10 + Source(args.Exception);
    }

    public static int First(int x)
    {
        var e = new InvalidOperationException();
        var dispatch = x < 0 ? Save(e) : Edi.Capture(e);
        var callback = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        var domain = AppDomain.CurrentDomain;
        stamp = 0;
        domain.FirstChanceException += callback;
        try { Fire(dispatch); }
        catch (Exception observed) when (observed == e) { return stamp * 10000 + Read(observed); }
        finally { domain.FirstChanceException -= callback; }
        return -1;
    }

    public static int OnlySite(int x)
    {
        var original = new InvalidOperationException();
        try
        {
            if (x < 0) StaticFire(original);
            Fire(Edi.Capture(original));
        }
        catch (Exception e) { return Site(e); }
        return -1;
    }

    public static int OnlySource(int x)
    {
        var original = new InvalidOperationException();
        try
        {
            if (x < 0) StaticFire(original);
            Fire(Edi.Capture(original));
        }
        catch (Exception e) { return Source(e); }
        return -1;
    }

    public static int Managed(int x)
    {
        var original = new InvalidOperationException();
        var saved = Save(original);
        try
        {
            if (x < 0) StaticFire(original);
            Fire(saved);
        }
        catch (Exception e) { return Site(e) * 10 + Source(e); }
        return -1;
    }

    public static int RealOffsets(int x)
    {
        var e = new InvalidOperationException();
        var saved = x < 0 ? Save(e) : Edi.Capture(e);
        int offset = -1;
        int originalSite = 0;
        try
        {
            try { Fire(saved); }
            catch (Exception first)
            {
                var trace = new StackTrace(first);
                var caller = trace.GetFrame(trace.FrameCount - 2);
                if (!caller.HasILOffset() || caller.GetMethod().Name != nameof(Fire)) return -1;
                offset = caller.GetILOffset();
                originalSite = first.TargetSite.MetadataToken;
                throw;
            }
        }
        catch (Exception again)
        {
            var trace = new StackTrace(again);
            var caller = trace.GetFrame(trace.FrameCount - 2);
            if (offset < 0 || caller.GetILOffset() != offset) return -2;
            if (again.TargetSite.MetadataToken != originalSite) return -3;
            return Site(again) * 10 + Source(again);
        }
        return -4;
    }

    public static int BuiltinOffset(int x)
    {
        var saved = Edi.Capture(new InvalidOperationException());
        try
        {
            try { Fire(saved); }
            catch (Exception e)
            {
                if (x < 0) throw;
                if (x == 0) Fire(Edi.Capture(e));
                Fire(saved);
            }
        }
        catch (Exception again)
        {
            var frame = new StackTrace(again).GetFrame(0);
            if (frame.GetMethod().MetadataToken != again.TargetSite.MetadataToken) return -2;
            var offset = frame.GetILOffset();
            return frame.HasILOffset() == (offset != -1) ? offset : -3;
        }
        return -4;
    }

    // Reading an explicit Source leaves the method uncached. Clearing
    // Source must not erase a method observed through either getter.
    public static int Clear(int x)
    {
        var e = new InvalidOperationException();
        try
        {
            try { Fire(Edi.Capture(e)); }
            catch (Exception seen)
            {
                if (x == 0 || x == 1) seen.Source = "manual";
                if (x == int.MaxValue) Site(seen);
                if (x != int.MinValue) Source(seen);
                if (x != 1) seen.Source = null;
                Seed(seen);
            }
        }
        catch (Exception seen) when (seen == e) { return Read(seen); }
        return -1;
    }

    public static int Chain(int x)
    {
        var child = new InvalidOperationException();
        try
        {
            try { Fire(x < 0 ? Save(child) : Edi.Capture(child)); }
            catch (Exception cause)
            {
                if (x == -1 || x == 1) Source(cause);
                var outer = new Exception("outer", cause);
                if (x == int.MaxValue || x == int.MinValue) Fire(Edi.Capture(outer));
                Seed(outer);
            }
        }
        catch (Exception root) when (root.InnerException == child)
        {
            if (root.GetBaseException() != child) return -2;
            GC.Collect();
            return Read(root) * 10000 + Read(root.InnerException);
        }
        return -1;
    }

    private static bool Inspect(Exception e, int x)
    {
        if (x == 1) Source(e);
        if (x == -1) Site(e);
        try { Seed(e); }
        catch (Exception local) when (local == e)
        {
            if (x == int.MinValue) Source(local);
            return x < 0;
        }
        return false;
    }

    public static int Filter(int x)
    {
        var child = new InvalidOperationException();
        try { Fire(Edi.Capture(child)); }
        catch (Exception seen) when (Inspect(seen, x)) { return Read(seen); }
        catch (Exception seen) when (seen == child) { return -Read(seen); }
        return -1;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void StaticFire(Exception e) { Edi.Throw(e); }

    public static int StaticFirst(int x)
    {
        var e = new InvalidOperationException();
        if (x == 1) e.Source = "explicit";
        if (x < 0)
        {
            try { Seed(e); }
            catch (Exception caught) { if (x == -1) Source(caught); }
        }
        try { StaticFire(e); }
        catch (Exception seen) when (seen == e)
        {
            if (seen.StackTrace.Contains("ExceptionDispatchInfo.Throw(")) return -1;
            var trace = new StackTrace(seen);
            int first = trace.FrameCount - 4;
            if (first < 0) return -2;
            var inst = trace.GetFrame(first).GetMethod();
            var other = trace.GetFrame(first + 1).GetMethod();
            if (inst.Name != nameof(Edi.Throw) || other.Name != nameof(Edi.Throw)) return -3;
            if (inst.IsStatic || !other.IsStatic || inst.MetadataToken == other.MetadataToken) return -4;
            return Read(seen);
        }
        return -5;
    }

    public static int StaticAgain(int x)
    {
        var e = new InvalidOperationException();
        try
        {
            try { StaticFire(e); }
            catch (Exception seen)
            {
                if (x == -1 || x == 1) Source(seen);
                if (x == 0) throw;
                if (x == 1 || x == int.MaxValue) Seed(seen);
                if (x < 0) Fire(Edi.Capture(seen));
            }
        }
        catch (Exception seen) when (seen == e) { return Read(seen); }
        return -1;
    }

    public static int StaticNotify(int x)
    {
        var e = new InvalidOperationException();
        if (x < 0)
        {
            try { Seed(e); }
            catch (Exception caught) { if (x == -1) Site(caught); }
        }
        var domain = AppDomain.CurrentDomain;
        var callback = new EventHandler<FirstChanceExceptionEventArgs>(Observe);
        domain.FirstChanceException += callback;
        try { StaticFire(e); }
        catch (Exception seen) when (seen == e) { return stamp * 10000 + Read(seen); }
        finally { domain.FirstChanceException -= callback; }
        return -1;
    }

    public static int ExplicitSource(int x)
    {
        var e = new InvalidOperationException();
        e.Source = "manual";
        try
        {
            if (x < 0) StaticFire(e);
            Fire(Edi.Capture(e));
        }
        catch (Exception seen) { return Source(seen); }
        return -1;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Throw(Exception e) { throw e; }

    public static int MethodToken(int x)
    {
        var e = new InvalidOperationException();
        try
        {
            if (x == 0) StaticFire(e);
            if (x == 1) Fire(Edi.Capture(e));
            if (x == -1) Throw(e);
            if (x == int.MinValue) Fire(Save(e));
            try { StaticFire(e); }
            catch (Exception caught) { Source(caught); }
            Throw(e);
        }
        catch (Exception seen) when (seen == e)
        {
            if (x == -1 && Source(seen) != 2) return -1;
            return seen.TargetSite.MetadataToken;
        }
        return -2;
    }

    // The static wrapper is hidden in strings but visible to GetFrame.
    public static int StaticOffset(int x)
    {
        var e = new InvalidOperationException();
        try { StaticFire(e); }
        catch (Exception seen)
        {
            var frame = new StackTrace(seen, 1).GetFrame(0);
            if (frame.GetMethod().Name != nameof(Edi.Throw) || !frame.GetMethod().IsStatic) return -2;
            var offset = frame.GetILOffset();
            return frame.HasILOffset() == (offset != -1) ? offset : -3;
        }
        return -4;
    }

    public static int MixedStack(int x)
    {
        var e = new InvalidOperationException();
        var saved = Edi.Capture(e);
        try { StaticFire(e); }
        catch (Exception current)
        {
            if (x < 0) saved = Edi.Capture(current);
            if (x == 1) Source(current);
        }
        try { Fire(saved); }
        catch (Exception current) { if (x == 0) current.Source = "explicit"; }
        try { StaticFire(e); }
        catch (Exception seen)
        {
            var trace = new StackTrace(seen);
            int flags = 0;
            for (int i = 0; i < trace.FrameCount; ++i)
            {
                var m = new StackTrace(seen, i).GetFrame(0).GetMethod();
                if (m.MetadataToken != trace.GetFrame(i).GetMethod().MetadataToken) return -1;
                if (m.Name == nameof(Edi.Throw)) flags = flags * 10 + (m.IsStatic ? 2 : 1);
            }
            return flags * 10000 + Read(seen);
        }
        return -2;
    }

    private static int mode;
    private static int armed;

    private static void ReplayInside(object sender, FirstChanceExceptionEventArgs args)
    {
        if (armed == 0) return;
        armed = 0;
        var current = args.Exception;
        if (mode == -1 || mode == 1) Source(current);
        try
        {
            if (mode == int.MaxValue) StaticFire(current);
            if (mode < 0) Fire(Edi.Capture(current));
            Seed(current);
        }
        catch (Exception nested) when (nested == current)
        {
            stamp = Read(nested);
        }
    }

    public static int DuringNotify(int x)
    {
        var e = new InvalidOperationException();
        var domain = AppDomain.CurrentDomain;
        var callback = new EventHandler<FirstChanceExceptionEventArgs>(ReplayInside);
        mode = x;
        stamp = 0;
        armed = 1;
        domain.FirstChanceException += callback;
        try { StaticFire(e); }
        catch (Exception seen) when (seen == e)
        {
            return stamp * 10000 + Read(seen);
        }
        finally { domain.FirstChanceException -= callback; }
        return -1;
    }

    // Keep the actual MethodDefs and method bodies beside the oracle.
    // This helper runs only in the Microsoft reference process.
    private static void Report()
    {
        foreach (var types in new[] { Type.EmptyTypes, new[] { typeof(Exception) } })
        {
            var method = typeof(Edi).GetMethod(nameof(Edi.Throw), types);
            var bytes = method.GetMethodBody().GetILAsByteArray();
            Console.Error.WriteLine(method.Module.ModuleVersionId + "\t" + method.MetadataToken +
                "\t" + Convert.ToHexString(bytes));
        }
    }

    private static void Write(string name, Converter<int, int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Origin\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
        Write(nameof(Fresh), Fresh);
        Write(nameof(Again), Again);
        Write(nameof(Restore), Restore);
        Write(nameof(First), First);
        Write(nameof(RealOffsets), RealOffsets);
        Write(nameof(OnlySite), OnlySite);
        Write(nameof(OnlySource), OnlySource);
        Write(nameof(Managed), Managed);
        Write(nameof(Clear), Clear);
        Write(nameof(Chain), Chain);
        Write(nameof(Filter), Filter);
        Write(nameof(StaticFirst), StaticFirst);
        Write(nameof(StaticAgain), StaticAgain);
        Write(nameof(StaticNotify), StaticNotify);
        Write(nameof(ExplicitSource), ExplicitSource);
        Write(nameof(MethodToken), MethodToken);
        Write(nameof(MixedStack), MixedStack);
        Write(nameof(DuringNotify), DuringNotify);
        Write(nameof(BuiltinOffset), BuiltinOffset);
        Write(nameof(StaticOffset), StaticOffset);

        Report();
    }
}
"""

INPUTS = [0, 1, -1, -2147483648, 2147483647]
# Read encodes the method name, assembly, frame/method token comparison
# and frame count. First chance and nested catches add a second observation.
PATHS = {
    "Fresh": [1113, 1113, 1313, 1113, -2215],
    "Again": [2212, 1122, 1122, 1122, 1113],
    "Restore": [1116, 2226, 2226, 2226, 1116],
    "First": [1111113, 1111113, 3222215, 3222215, 1111113],
    "RealOffsets": [11, 11, 22, 22, 11],
    "OnlySite": [1] * 5,
    "OnlySource": [1] * 5,
    "Managed": [22] * 5,
    "Clear": [2212, 2312, 1122, 2212, 1122],
    "Chain": [22121113, 22121113, 22122215, 11132215, 11131113],
    "Filter": [-2212, -1122, 1122, 2212, -2212],
    "StaticFirst": [1114, 1314, 2216, 2216, 1114],
    "StaticAgain": [1114, 1122, 1117, 1117, 2212],
    "StaticNotify": [1111114, 1111114, 3222216, 3222216, 1111114],
    "ExplicitSource": [3] * 5,
    "MethodToken": [100696193, 100696193, 100663322, 100663298, 100696193],
    "MixedStack": [1121317, 1121117, 121121121, 121121121, 1121117],
    "DuringNotify": [22122215, 11221125, 11141117, 11141117, 11151118],
}
OFFSETS = ["BuiltinOffset", "StaticOffset"]


def prepare(out):
    out.mkdir(parents=True)
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=90).strip()
    (out / "sdk.txt").write_text(sdk + "\n", encoding="utf-8")
    require(sdk == "10.0.403", sdk)
    config = "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>"
    app = build(out / "app", "OriginApp", SOURCE, config)
    # Same assembly name, version, type and Throw signatures. This unrelated
    # input must not supply metadata for the runtime implementation.
    decoy = build(out / "decoy", "System.Private.CoreLib", """
namespace System.Runtime.ExceptionServices;
public sealed class ExceptionDispatchInfo
{
    public void Throw() {}
    public static void Throw(System.Exception e) {}
}""", "<AssemblyVersion>10.0.0.0</AssemblyVersion></PropertyGroup>")
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", app],
                            capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "definitions.tsv").write_bytes(result.stderr)
    require(result.returncode == 0, result.stderr)
    methods = [line.split("\t") for line in result.stderr.decode().splitlines()]
    require(len(methods) == 2 and len(methods[0]) == len(methods[1]) == 3, methods)
    require(methods[0][0] == methods[1][0] and methods[0][1] != methods[1][1], methods)
    require(int(methods[0][1]) == PATHS["MethodToken"][0], methods)
    rows = result.stdout.splitlines(keepends=True)
    decoded = [row.decode().split() for row in rows]
    require(len(rows) == len(PATHS) + len(OFFSETS), decoded)
    positive = [["Origin", name, *map(str, values)] for name, values in PATHS.items()]
    require(decoded[:len(PATHS)] == positive, decoded)
    reference = []
    for name, row, method in zip(OFFSETS, decoded[len(PATHS):], methods):
        values = list(map(int, row[2:]))
        length = len(bytes.fromhex(method[2]))
        require(row[:2] == ["Origin", name] and len(values) == len(INPUTS)
                and all(0 <= offset < length for offset in values), row)
        reference.append(values)
    missing = [list(PATHS).index(name) for name in ["OnlySite", "OnlySource", "Managed", "ExplicitSource"]]
    (out / "positive.tsv").write_bytes(b"".join(rows[:len(PATHS)]))
    (out / "missing.tsv").write_bytes(b"".join(rows[i] for i in missing))
    (out / "offsets.tsv").write_bytes(b"".join(rows[len(PATHS):]))
    return app, decoy, reference


def verify_dispatch(out):
    # These two one-call helpers enter the existing ExceptionExtra services.
    # The constrained Throw IL service is not a linked user-call edge.
    dispatch = (out / "positive.dispatch.tsv").read_text(encoding="utf-8").splitlines()
    records = [row.split("\t") for row in dispatch]
    for owner, opcode, service in [("Origin::Fire", "6F", "00000012"),
                                    ("Origin::StaticFire", "28", "00000013")]:
        calls = [row for row in records if row[0] == owner]
        require(calls and len(calls) % 2 == 0, owner)
        for call, event in zip(calls[::2], calls[1::2]):
            require(call[1:3] == ["IL_0001", opcode] and event[1] == call[1] and call[4:] == event[4:]
                    and 0x10000 <= int(event[2], 16) < 0x20000 and event[3] == service, (call, event))
    managed = (out / "positive.managed.tsv").read_text(encoding="utf-8")
    require("ExceptionDispatchInfo::Throw" not in managed, "unexpected managed dispatch entry")


def verify(hosts, runtime, out):
    fx = framework(runtime)
    app, decoy, reference = prepare(out)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    files = [app, decoy, *fx, plain, audit, *sorted(out.glob("*.tsv"))]
    hashes = {p: hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
    (out / "inputs.sha256").write_text("".join(
        f"{digest}  {path.relative_to(out) if path.is_relative_to(out) else path.name}\n"
        for path, digest in hashes.items()), encoding="utf-8")
    good = [f"PASS Origin::{name} 5" for name in PATHS]
    good.append(f"NovaCLR priority methods={len(PATHS)} rows={len(INPUTS) * len(PATHS)} exceptions=0")
    refused = ["PASS Origin::Managed 5", "PASS Origin::ExplicitSource 5",
               "NovaCLR priority methods=4 rows=20 exceptions=0"]
    for method, token in [("Site", 0x06000004), ("Source", 0x06000005)]:
        for x in INPUTS:
            refused.append(f"Origin::Only{method} input={x} expected=1 actual=-2147483648 status=5")
            refused.append(f"  invoke: 0x{token:08X} IL_0001: dispatch diagnostic requires loaded CoreLib "
                           f"[OriginApp.dll!Origin.{method}]")
    # The raw JIT positions remain in offsets.tsv. Check the actual throw
    # and the static wrapper's callvirt in the reference MethodDef bodies.
    methods = [line.split() for line in (out / "definitions.tsv").read_text(encoding="utf8").splitlines()]
    instance, wrapper = [bytes.fromhex(row[2]) for row in methods]
    require(instance[-1] == 0x7A and wrapper[-6] == 0x6F and wrapper[-1] == 0x2A and
            int.from_bytes(wrapper[-5:-1], "little") == int(methods[0][1]), methods)
    mapped = ["NovaCLR priority methods=2 rows=10 exceptions=0"]
    for name, values, il in zip(OFFSETS, reference, [len(instance) - 1, len(wrapper) - 6], strict=True):
        for x, value in zip(INPUTS, values):
            mapped.append(f"Origin::{name} input={x} expected={value} actual={il} status=0")
    cases = [("positive", fx, "positive", 0, good), ("missing", [], "missing", 1, refused),
             ("decoy", [fx[0], decoy], "missing", 1, refused), ("offsets", fx, "offsets", 1, mapped)]
    for label, loads, table, code, want in cases:
        for host in (plain, audit):
            trace = [out / f"{label}.dispatch.tsv", out / f"{label}.managed.tsv"] if host == audit else []
            result = subprocess.run([host, *args(loads), app, out / f"{table}.tsv", *trace],
                                    capture_output=True, timeout=180)
            log = result.stdout + result.stderr
            (out / f"{label}.{host.stem}.log").write_bytes(log)
            require(result.returncode == code and log.decode().splitlines() == want,
                    (label, host.name, result.returncode, log))
    verify_dispatch(out)
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == h for p, h in hashes.items()), "input drift")
    print(f"PASS both hosts: {len(INPUTS) * len(PATHS)} origin comparisons, 20 refusals and 20 recovery checks each")
    print("Known difference: 10 instruction offsets per host differ from JIT expression positions.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
