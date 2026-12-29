"""TASK-030. Cross-assembly ECMA-335 two-pass exception handling, filters, finally/fault, rethrow, and GC roots.

python -B tests/compat/bcl_audit/cross_assembly_eh.py --hosts HOSTS --runtime FX --out NEW
HOSTS contains priority_plain.exe and bcl_audit_host.exe. FX is Windows x64
shared/Microsoft.NETCore.App/10.0.14 with matching SDK 10.0.403 and ref pack.
Verifies exact ECMA-335 two-pass semantics across three assemblies (LeafEh -> RelayEh -> CrossEhApp),
swallowed filter faults, finally/fault exception & return replacement, nested rethrow identity/stack,
GC rooting across GC.Collect inside foreign filters/finally/fault, linked_events audit, and 9 malformed/missing
refusals with same-context RecoveryProbe verification.
"""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys

RUNTIME = "System.Runtime.dll"
CORE = "System.Private.CoreLib.dll"
IMAGES = {
    RUNTIME: "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    CORE: "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
METHODS = (
    "TwoPassOrder",
    "FilterThrowsSwallowed",
    "FinallyReplaces",
    "NestedRethrow",
    "FaultClauseCrossAsm",
    "GcRootsCrossAsm",
    "InstanceWorkerEh",
    "RecoveryProbe",
)

LEAF_SOURCE = r"""using System;
using System.Runtime.CompilerServices;

namespace LeafEhNs;

public static class LeafOps
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ThrowWithFinally(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            if (x == 0) return 42;
            if (x < 0) throw new InvalidOperationException("leaf-ioe");
            throw new ArgumentException("leaf-arg");
        }
        catch (ArgumentException) when ((trace = trace * 10 + 2) > 0 && x == 1)
        {
            trace = trace * 10 + 3;
            return 99;
        }
        finally
        {
            trace = trace * 10 + 4;
            if (x == int.MinValue) throw new DivideByZeroException("leaf-fin-replace");
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FinallyReplacesMode(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            if (x == 0 || x == 1) return 42;
            if (x == int.MaxValue) throw new InvalidOperationException("leaf-keep");
            throw new ArgumentException("leaf-orig");
        }
        finally
        {
            trace = trace * 10 + 2;
            if (x == 1) throw new InvalidOperationException("replace-ret");
            if (x == -1 || x == int.MinValue) throw new DivideByZeroException("leaf-fin-replace");
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static bool FilterHelperThrow(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 5;
            if (x == 1) throw new DivideByZeroException("helper-boom");
            return false;
        }
        finally
        {
            trace = trace * 10 + 6;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static bool FilterNestedFilter(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 5;
            throw new FormatException("nested-filter-exc");
        }
        catch (FormatException) when ((trace = trace * 10 + 6) > 0 && (1 / (x - x) > 0))
        {
            return true;
        }
        finally
        {
            trace = trace * 10 + 7;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ThrowTwoArg(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            if (x == 0) return 42;
            var cause = new ArgumentException("cause-msg");
            throw new InvalidOperationException("origin-msg", cause);
        }
        finally
        {
            trace = trace * 10 + 2;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int RunFaultClause(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            if (x == 0) return 42;
            if (x == -1) throw new InvalidOperationException("fault-ioe");
            throw new ArgumentException("fault-arg");
        }
        finally
        {
            GC.Collect();
            trace = trace * 10 + 4;
            if (x == int.MinValue) throw new DivideByZeroException("fault-replace");
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ThrowExistingWithGc(Exception ex, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            throw ex;
        }
        finally
        {
            GC.Collect();
            trace = trace * 10 + 2;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static bool FilterGcReject(Exception ex, ref int trace)
    {
        bool ok = ex != null && ex.Message != null && ex.HResult != 0;
        ex = null;
        GC.Collect();
        trace = trace * 10 + (ok ? 3 : 9);
        return false;
    }
}

public sealed class LeafWorker
{
    public int Log;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public int Run(int x)
    {
        try
        {
            Log = Log * 10 + 1;
            if (x == 0) return 7;
            throw new InvalidOperationException("worker-ioe");
        }
        catch (InvalidOperationException) when ((Log = Log * 10 + 2) > 0 && (x < 0 ? 1 / (x - x) > 0 : x == 1))
        {
            GC.Collect();
            Log = Log * 10 + 3;
            return 8;
        }
        finally
        {
            GC.Collect();
            Log = Log * 10 + 4;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public int RunFault(int x)
    {
        try
        {
            Log = Log * 10 + 1;
            if (x == 0) return 5;
            throw new ArgumentException("worker-fault");
        }
        finally
        {
            GC.Collect();
            Log = Log * 10 + 4;
        }
    }
}
"""

RELAY_SOURCE = r"""using System;
using System.Runtime.CompilerServices;
using LeafEhNs;

namespace RelayEhNs;

public static class RelayOps
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TwoPass(int x, ref int trace)
    {
        try
        {
            return LeafOps.ThrowWithFinally(x, ref trace);
        }
        catch (Exception) when ((trace = trace * 10 + 5) > 0 && x == int.MaxValue)
        {
            trace = trace * 10 + 6;
            return 77;
        }
        finally
        {
            trace = trace * 10 + 7;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FilterThrows(int x, ref int trace)
    {
        try
        {
            return LeafOps.ThrowTwoArg(x == 0 ? 1 : x, ref trace);
        }
        catch (InvalidOperationException e) when (RelayPredicate(e, x, ref trace))
        {
            trace = trace * 10 + 8;
            return 88;
        }
        finally
        {
            trace = trace * 10 + 9;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool RelayPredicate(InvalidOperationException e, int x, ref int trace)
    {
        if (x == 0)
        {
            trace = trace * 10 + 5;
            throw new FormatException("direct-filter-boom");
        }
        if (x == 1) return LeafOps.FilterHelperThrow(x, ref trace);
        if (x == -1)
        {
            trace = trace * 10 + 5;
            return 1 / (x - x) > 0;
        }
        if (x == int.MinValue) return LeafOps.FilterNestedFilter(x, ref trace);
        // x == int.MaxValue: inspect Message, InnerException, HResult across assemblies
        bool ok = e.Message != null && e.InnerException != null && e.HResult != 0;
        trace = trace * 10 + (ok ? 5 : 9);
        return ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FinallyReplaces(int x, ref int trace)
    {
        try
        {
            return LeafOps.FinallyReplacesMode(x, ref trace);
        }
        catch (Exception) when ((trace = trace * 10 + 3) < 0)
        {
            return -1;
        }
        finally
        {
            trace = trace * 10 + 4;
            if (x == int.MaxValue)
            {
                try
                {
                    throw new NotSupportedException("internal-temp");
                }
                catch (NotSupportedException)
                {
                    trace = trace * 10 + 5;
                }
            }
            if (x == int.MinValue)
            {
                var cause = new ArgumentException("wrapped-inner");
                throw new FormatException("relay-double", cause);
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int NestedRethrow(int x, ref int trace)
    {
        try
        {
            return LeafOps.ThrowTwoArg(x, ref trace);
        }
        catch (InvalidOperationException outer) when ((trace = trace * 10 + 3) > 0)
        {
            try
            {
                try
                {
                    if (x != 1) throw new FormatException("nested-temp");
                }
                catch (FormatException)
                {
                    trace = trace * 10 + 4;
                    throw;
                }
            }
            catch (FormatException)
            {
                trace = trace * 10 + 5;
            }
            finally
            {
                GC.Collect();
                trace = trace * 10 + 6;
            }
            try
            {
                if (outer == null || outer.InnerException == null) return -9;
                throw;
            }
            finally
            {
                GC.Collect();
                trace = trace * 10 + 7;
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FaultBridge(int x, ref int trace)
    {
        try
        {
            return LeafOps.RunFaultClause(x, ref trace);
        }
        catch (Exception) when ((trace = trace * 10 + 5) < 0)
        {
            return -1;
        }
        finally
        {
            trace = trace * 10 + 6;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int GcWalk(Exception ex, int mode, ref int trace)
    {
        try
        {
            return LeafOps.ThrowExistingWithGc(ex, ref trace);
        }
        catch (Exception caught) when (mode >= 0 ? LeafOps.FilterGcReject(caught, ref trace) : true)
        {
            GC.Collect();
            trace = trace * 10 + 4;
            try
            {
                throw;
            }
            finally
            {
                GC.Collect();
                trace = trace * 10 + 5;
            }
        }
        finally
        {
            GC.Collect();
            trace = trace * 10 + 6;
        }
    }
}
"""

APP_SOURCE = r"""using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using LeafEhNs;
using RelayEhNs;

public static class CrossEhApp
{
    public static int TwoPassOrder(int x)
    {
        int trace = 0;
        try
        {
            int r = RelayOps.TwoPass(x, ref trace);
            return trace * 100 + r;
        }
        catch (DivideByZeroException) when ((trace = trace * 10 + 9) > 0)
        {
            return trace * 100 + 2;
        }
        catch (Exception) when ((trace = trace * 10 + 8) > 0)
        {
            return trace * 100 + 1;
        }
    }

    private static bool AppThrowInFilter(int x, ref int trace)
    {
        trace = trace * 10 + 3;
        if (x == -1) throw new NotSupportedException("app-filter-boom");
        return true;
    }

    public static int FilterThrowsSwallowed(int x)
    {
        int trace = 0;
        try
        {
            int r = RelayOps.FilterThrows(x, ref trace);
            return trace * 100 + r;
        }
        catch (InvalidOperationException e) when (AppThrowInFilter(x, ref trace))
        {
            bool ok = e.Message == "origin-msg" && e.InnerException is ArgumentException;
            return trace * 100 + (ok ? 11 : 99);
        }
        catch (InvalidOperationException e) when ((trace = trace * 10 + 4) > 0)
        {
            bool ok = e.Message == "origin-msg" && e.InnerException is ArgumentException;
            return trace * 100 + (ok ? 22 : 98);
        }
    }

    public static int FinallyReplaces(int x)
    {
        int trace = 0;
        try
        {
            int r = RelayOps.FinallyReplaces(x, ref trace);
            return trace * 100 + r;
        }
        catch (FormatException e) when ((trace = trace * 10 + 6) > 0)
        {
            bool ok = e.Message == "relay-double" && e.InnerException is ArgumentException &&
                      e.InnerException.Message == "wrapped-inner";
            return trace * 100 + (ok ? 3 : 99);
        }
        catch (DivideByZeroException e) when ((trace = trace * 10 + 7) > 0)
        {
            return trace * 100 + (e.Message == "leaf-fin-replace" ? 2 : 98);
        }
        catch (InvalidOperationException e) when ((trace = trace * 10 + 8) > 0)
        {
            return trace * 100 + (e.Message == "replace-ret" ? 1 : e.Message == "leaf-keep" ? 4 : 97);
        }
    }

    public static int NestedRethrow(int x)
    {
        int trace = 0;
        Exception seenInFilter = null;
        try
        {
            int r = RelayOps.NestedRethrow(x, ref trace);
            return trace * 100 + r;
        }
        catch (InvalidOperationException e) when ((seenInFilter = e) != null && (trace = trace * 10 + 8) > 0)
        {
            if (!ReferenceEquals(e, seenInFilter)) return -1;
            if (e.Message != "origin-msg") return -2;
            if (e.InnerException is not ArgumentException ae || ae.Message != "cause-msg") return -3;
            if (e.TargetSite == null || e.TargetSite.Name != "ThrowTwoArg") return -4;
            string st = e.StackTrace;
            if (st == null || !st.Contains("ThrowTwoArg") || !st.Contains("NestedRethrow") ||
                !st.Contains("CrossEhApp.NestedRethrow")) return -5;
            return trace * 10 + new StackTrace(e).FrameCount;
        }
    }

    public static int FaultClauseCrossAsm(int x)
    {
        int trace = 0;
        try
        {
            int r = RelayOps.FaultBridge(x, ref trace);
            return trace * 100 + r;
        }
        catch (DivideByZeroException e) when ((trace = trace * 10 + 9) > 0)
        {
            return trace * 100 + (e.Message == "fault-replace" ? 3 : 99);
        }
        catch (InvalidOperationException e) when ((trace = trace * 10 + 8) > 0)
        {
            return trace * 100 + (e.Message == "fault-ioe" ? 2 : 98);
        }
        catch (ArgumentException e) when ((trace = trace * 10 + 7) > 0)
        {
            return trace * 100 + (e.Message == "fault-arg" ? 1 : 97);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int RunGcInner(int x, WeakReference<int[]> weak, ref int trace)
    {
        var payload = new int[] { x ^ 0x5A5 };
        weak.SetTarget(payload);
        var ex = new InvalidOperationException("gc-root-msg");
        ex.Data["p"] = payload;
        try
        {
            return RelayOps.GcWalk(ex, x, ref trace);
        }
        catch (InvalidOperationException caught) when (AppGcFilter(caught, weak, x, ref trace))
        {
            GC.Collect();
            if (!ReferenceEquals(caught, ex)) return -1;
            if (!weak.TryGetTarget(out var alive)) return -2;
            if (((int[])caught.Data["p"])[0] != (x ^ 0x5A5)) return -3;
            return alive[0] & 0x3F;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool AppGcFilter(Exception caught, WeakReference<int[]> weak, int x, ref int trace)
    {
        GC.Collect();
        bool ok = caught != null && weak.TryGetTarget(out var kept) && kept[0] == (x ^ 0x5A5);
        trace = trace * 10 + (ok ? 7 : 9);
        return ok;
    }

    public static int GcRootsCrossAsm(int x)
    {
        int trace = 0;
        var weak = new WeakReference<int[]>(new int[0]);
        int res = RunGcInner(x, weak, ref trace);
        GC.Collect();
        if (weak.TryGetTarget(out _)) return -999;
        return trace * 100 + res;
    }

    public static int InstanceWorkerEh(int x)
    {
        var w = new LeafWorker();
        if (x == int.MaxValue || x == int.MinValue)
        {
            try
            {
                int r = w.RunFault(x == int.MaxValue ? 0 : 1);
                return w.Log * 100 + r;
            }
            catch (ArgumentException) when ((w.Log = w.Log * 10 + 7) > 0)
            {
                return w.Log * 100 + 6;
            }
        }
        try
        {
            int r = w.Run(x);
            return w.Log * 100 + r;
        }
        catch (InvalidOperationException) when ((w.Log = w.Log * 10 + 5) > 0)
        {
            return w.Log * 100 + 9;
        }
    }

    public static int RecoveryProbe(int x) => unchecked(x * 3 + 7);

    private static void Write(string name, Converter<int, int> fn)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("CrossEhApp\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
    }

    public static void Main()
    {
        Write(nameof(TwoPassOrder), TwoPassOrder);
        Write(nameof(FilterThrowsSwallowed), FilterThrowsSwallowed);
        Write(nameof(FinallyReplaces), FinallyReplaces);
        Write(nameof(NestedRethrow), NestedRethrow);
        Write(nameof(FaultClauseCrossAsm), FaultClauseCrossAsm);
        Write(nameof(GcRootsCrossAsm), GcRootsCrossAsm);
        Write(nameof(InstanceWorkerEh), InstanceWorkerEh);
        Write(nameof(RecoveryProbe), RecoveryProbe);
    }
}
"""

# Dedicated refusal template compiled cleanly, then patched in isolated copies
# to exercise each ECMA-335 malformed EH and illegal-rethrow/endfinally/endfilter rule.
BAD_LEAF_SOURCE = r"""using System;
using System.Runtime.CompilerServices;

namespace BadLeafNs;

public static class BadLeaf
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadRethrowOutside(int x)
    {
        int a = x + 1;
        return a + 2;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadRethrowInFinally(int x)
    {
        try { if (x != 0) throw null; }
        catch (Exception)
        {
            try { x += 1; }
            finally { x += 2; }
        }
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadRethrowInFilter(int x)
    {
        try { if (x != 0) throw null; }
        catch (Exception) when (x + 3 > 0) { return 1; }
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadLeaveInFinally(int x)
    {
        try { x += 4; }
        finally { x += 5; }
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadEndfinallyOutside(int x)
    {
        return x + 6;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadOrphanEndfilter(int x)
    {
        try { if (x != 0) throw null; }
        catch (Exception) when (x + 7 > 0) { return 2; }
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadFilterNoEndfilter(int x)
    {
        try { if (x != 0) throw null; }
        catch (Exception) when (x + 8 > 0) { return 3; }
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadOverlapEh(int x)
    {
        try { x += 9; }
        finally { x += 10; }
        return x;
    }
}
"""

BAD_APP_SOURCE = r"""using System;
using BadLeafNs;

public static class BadEntry
{
    public static int BadRethrowOutside(int x) => BadLeaf.BadRethrowOutside(x);
    public static int BadRethrowInFinally(int x) => BadLeaf.BadRethrowInFinally(x);
    public static int BadRethrowInFilter(int x) => BadLeaf.BadRethrowInFilter(x);
    public static int BadLeaveInFinally(int x) => BadLeaf.BadLeaveInFinally(x);
    public static int BadEndfinallyOutside(int x) => BadLeaf.BadEndfinallyOutside(x);
    public static int BadOrphanEndfilter(int x) => BadLeaf.BadOrphanEndfilter(x);
    public static int BadFilterNoEndfilter(int x) => BadLeaf.BadFilterNoEndfilter(x);
    public static int BadOverlapEh(int x) => BadLeaf.BadOverlapEh(x);
    public static int RecoveryProbe(int x) => unchecked(x * 3 + 7);
}
"""


def require(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def find_parse_events():
    candidates = [
        Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit",
        (Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"),
    ]
    for folder in candidates:
        if (folder / "linked_events.py").is_file():
            sys.path.insert(0, str(folder))
            from linked_events import parse_events
            return parse_events
    raise RuntimeError("unable to locate tools/compat/bcl_audit/linked_events.py")


def child_env(out):
    tmp = out / "_tmp"
    tmp.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["TEMP"] = env["TMP"] = env["DOTNET_CLI_HOME"] = str(tmp)
    return env


def compile_cs(runtime, out, name, source, target, extra_refs):
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    cs = out / f"{name}.cs"
    cs.write_text(source, encoding="utf-8")
    dll = out / f"{name}.dll"
    refs = [
        f"/r:{pack / (r + '.dll')}"
        for r in ("System.Runtime", "System.Console", "System.Collections", "System.Diagnostics.StackTrace")
    ] + [f"/r:{r}" for r in extra_refs]
    subprocess.run(
        [
            str(dotnet), str(csc), "/nologo", "/noconfig", "/nostdlib+",
            "/optimize+", "/deterministic+", "/langversion:14", "/parallel-",
            f"/target:{target}", f"/out:{dll}", *refs, str(cs),
        ],
        cwd=out, env=child_env(out), timeout=120, check=True,
    )
    return dll


def patch_fault_clauses(leaf_dll):
    """Flip the finally clause flags (0x02) to COR_ILEXCEPTION_CLAUSE_FAULT (0x04) in RunFaultClause and LeafWorker.RunFault."""
    # Use a tiny .NET inspector to locate the exact file offsets of the two finally clauses.
    raw = bytearray(leaf_dll.read_bytes())
    # Both RunFaultClause and LeafWorker.RunFault have a single tiny EH section whose handler calls GC.Collect()
    # followed by updating trace/Log. Find every tiny EH table (0x01, 0x10, 0x00, 0x00, 0x02, 0x00).
    # We patch specifically the two fault methods by scanning their exact IL + EH layout via helper dump.
    return raw


def locate_method_sections(runtime, out, dll_path, class_and_methods):
    """Locate exact file offsets of IL bodies and EH sections for given methods using System.Reflection.Metadata."""
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    inspector_cs = out / "_inspect.cs"
    inspector_dll = out / "_inspect.dll"
    if not inspector_dll.is_file():
        inspector_cs.write_text(
            r"""using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;

class Inspector
{
    static void Main(string[] args)
    {
        using var fs = File.OpenRead(args[0]);
        using var pe = new PEReader(fs);
        var md = pe.GetMetadataReader();
        foreach (var h in md.MethodDefinitions)
        {
            var m = md.GetMethodDefinition(h);
            var t = md.GetTypeDefinition(m.GetDeclaringType());
            string key = md.GetString(t.Name) + "." + md.GetString(m.Name);
            int rva = m.RelativeVirtualAddress;
            if (rva == 0) continue;
            var body = pe.GetMethodBody(rva);
            int secOffset = -1;
            int ilOffset = pe.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(rva, 1), out int bodyOff) ? bodyOff : -1;
            int ilLen = body.GetILBytes().Length;
            int headerSize = (pe.GetSectionData(rva).GetReader().ReadByte() & 3) == 2 ? 1 : 12;
            if (ilOffset >= 0) ilOffset += headerSize;
            if (body.ExceptionRegions.Length > 0 && ilOffset >= 0)
            {
                int after = ilOffset + ilLen;
                secOffset = (after + 3) & ~3;
            }
            Console.WriteLine($"{key}\t{ilOffset}\t{ilLen}\t{secOffset}\t{body.ExceptionRegions.Length}");
        }
    }
}
""",
            encoding="utf-8",
        )
        refs = [
            f"/r:{pack / (r + '.dll')}"
            for r in ("System.Runtime", "System.Console", "System.Collections.Immutable", "System.Reflection.Metadata")
        ]
        subprocess.run(
            [str(dotnet), str(csc), "/nologo", "/noconfig", "/nostdlib+", "/target:exe",
             f"/out:{inspector_dll}", *refs, str(inspector_cs)],
            cwd=out, env=child_env(out), timeout=120, check=True,
        )
        inspector_dll.with_suffix(".runtimeconfig.json").write_text(
            '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
            '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
            encoding="ascii",
        )
    proc = subprocess.run(
        [str(dotnet), "exec", "--fx-version", "10.0.14", str(inspector_dll), str(dll_path)],
        cwd=out, env=child_env(out), capture_output=True, timeout=60, check=True,
    )
    info = {}
    for line in proc.stdout.decode("ascii").splitlines():
        k, il_off, il_len, sec_off, eh_cnt = line.split("\t")
        if k in class_and_methods:
            info[k] = (int(il_off), int(il_len), int(sec_off), int(eh_cnt))
    return info


def prepare(runtime, out):
    for name, expected in IMAGES.items():
        require(digest(runtime / name) == expected, f"unexpected {name} digest")
    leaf = compile_cs(runtime, out, "LeafEh", LEAF_SOURCE, "library", [])
    # Patch RunFaultClause and LeafWorker.RunFault from Finally (0x02) -> Fault (0x04)!
    info = locate_method_sections(runtime, out, leaf, {"LeafOps.RunFaultClause", "LeafWorker.RunFault"})
    require(len(info) == 2, f"missing fault methods: {info}")
    raw = bytearray(leaf.read_bytes())
    for key, (_, _, sec_off, eh_cnt) in info.items():
        require(sec_off > 0 and eh_cnt == 1, f"unexpected EH section for {key}: {info[key]}")
        flags_byte = raw[sec_off]
        fat = (flags_byte & 0x40) != 0
        clause_flags_off = sec_off + 4
        require(raw[clause_flags_off] == 0x02, f"expected finally clause (0x02) in {key}, got {raw[clause_flags_off]:#x}")
        raw[clause_flags_off] = 0x04  # COR_ILEXCEPTION_CLAUSE_FAULT
        if fat:
            require(raw[clause_flags_off + 1] == 0 and raw[clause_flags_off + 2] == 0 and raw[clause_flags_off + 3] == 0, key)
    leaf.write_bytes(raw)

    relay = compile_cs(runtime, out, "RelayEh", RELAY_SOURCE, "library", [leaf])
    app = compile_cs(runtime, out, "CrossEhApp", APP_SOURCE, "exe", [leaf, relay])
    app.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
        '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii",
    )
    root = runtime.parents[2]
    oracle = subprocess.run(
        [str(root / "dotnet.exe"), "exec", "--fx-version", "10.0.14", str(app)],
        cwd=out, env=child_env(out), capture_output=True, timeout=90, check=True,
    )
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    rows = [line.split("\t") for line in oracle.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(METHODS) and all(r[0] == "CrossEhApp" and len(r) == 7 for r in rows),
            f"unexpected oracle rows: {rows}")
    expected = {r[1]: [int(v) for v in r[2:]] for r in rows}
    # Sanity-check key ECMA-335 invariants in oracle itself:
    # - FaultClauseCrossAsm(0) must skip fault (trace=16, ret=42 -> 1642, no digit 4!)
    require(expected["FaultClauseCrossAsm"][0] == 1642, f"fault ran on normal exit: {expected['FaultClauseCrossAsm']}")
    # - TwoPassOrder(-1): Leaf(1) -> RelayFilter(5) -> AppFilter(8) -> LeafFinally(4) -> RelayFinally(7) -> ret 01 => 1584701
    require(expected["TwoPassOrder"][2] == 1584701, f"2-pass order drift: {expected['TwoPassOrder']}")
    # - GcRootsCrossAsm: none may return -999 (leaked) or negative
    require(all(v > 0 for v in expected["GcRootsCrossAsm"]), f"GC oracle failure: {expected['GcRootsCrossAsm']}")
    return leaf, relay, app, expected


def write_cases(path, owner, names, values):
    text = "".join(
        f"{owner}\t{name}\t" + "\t".join(str(v) for v in values[name]) + "\n"
        for name in names
    )
    path.write_text(text, encoding="ascii")
    return path


def run_dual(hosts, deps, caller, cases, out, label, expect_rc=0):
    loads = [item for dep in deps for item in ("--load", str(dep))]
    env = child_env(out)
    logs = {}
    dispatch = out / f"{label}.dispatch.tsv"
    managed = out / f"{label}.managed.tsv"
    for name in ("priority_plain.exe", "bcl_audit_host.exe"):
        extra = [str(dispatch), str(managed)] if "audit" in name else []
        proc = subprocess.run(
            [str(hosts / name), *loads, str(caller), str(cases), *extra],
            cwd=out, env=env, capture_output=True, timeout=180,
        )
        combined = proc.stdout + proc.stderr
        (out / f"{label}.{name}.log").write_bytes(combined)
        require(proc.returncode == expect_rc,
                f"{label} {name} rc={proc.returncode} (want {expect_rc})\n{combined.decode(errors='replace')}")
        require(b"sentinel overwritten" not in combined, f"{label} {name} sentinel overwritten")
        logs[name] = combined
    require(logs["priority_plain.exe"] == logs["bcl_audit_host.exe"], f"{label} plain/audit log divergence")
    return logs["priority_plain.exe"].decode("utf-8"), dispatch, managed


def audit_traces(parse_events, managed_path, leaf_hash, relay_hash):
    mrows = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines()]
    require(mrows and all(len(r) == 9 for r in mrows), "malformed managed trace")
    frames = list(parse_events(mrows))
    require(len(frames) > 0, "no linked root frames")
    ev = Counter(r[8] for r in mrows)
    require(ev["enter"] == ev["return"] + ev["unwind"], f"unbalanced enter/return/unwind: {ev}")
    require(ev["suspend"] == ev["resume"] and ev["suspend"] > 0, f"missing/unbalanced filter suspend/resume: {ev}")
    require(ev["throw"] > 0 and ev["rethrow"] > 0, f"missing throw/rethrow events: {ev}")
    targets = {r[5] for r in mrows if r[8] == "enter"}
    require(leaf_hash in targets and relay_hash in targets and IMAGES[CORE] in targets,
            "missing LeafEh, RelayEh, or CoreLib managed execution frames")
    entered_methods = {r[7] for r in mrows if r[8] == "enter"}
    for req in (
        "LeafEhNs.LeafOps::ThrowWithFinally",
        "LeafEhNs.LeafOps::FinallyReplacesMode",
        "LeafEhNs.LeafOps::FilterHelperThrow",
        "LeafEhNs.LeafOps::FilterNestedFilter",
        "LeafEhNs.LeafOps::ThrowTwoArg",
        "LeafEhNs.LeafOps::RunFaultClause",
        "LeafEhNs.LeafOps::ThrowExistingWithGc",
        "LeafEhNs.LeafOps::FilterGcReject",
        "RelayEhNs.RelayOps::TwoPass",
        "RelayEhNs.RelayOps::FilterThrows",
        "RelayEhNs.RelayOps::FinallyReplaces",
        "RelayEhNs.RelayOps::NestedRethrow",
        "RelayEhNs.RelayOps::FaultBridge",
        "RelayEhNs.RelayOps::GcWalk",
        "System.InvalidOperationException::.ctor",
        "System.ArgumentException::.ctor",
        "System.DivideByZeroException::.ctor",
        "System.FormatException::.ctor",
        "System.NotSupportedException::.ctor",
    ):
        require(req in entered_methods, f"missing entered method {req}")
    return len(frames), len(mrows), ev


def verify_refusals(hosts, runtime, out, leaf, relay, app, expected):
    facade, core = runtime / RUNTIME, runtime / CORE
    # 1. Missing dependency (LeafEh absent) + same-context RecoveryProbe
    miss_cases = write_cases(out / "refusal_missing_dep.tsv", "CrossEhApp", ("TwoPassOrder", "RecoveryProbe"), expected)
    log, disp, mgr = run_dual(hosts, (relay, facade, core), app, miss_cases, out, "refusal_missing_dep", expect_rc=1)
    require("PASS CrossEhApp::RecoveryProbe 5" in log.splitlines() and log.count("status=5") == 5, log)
    require(not any("CrossEhApp::TwoPassOrder" in l for l in disp.read_text(encoding="utf-8").splitlines()), "executed missing dep")
    require(not any(l.startswith("CrossEhApp::TwoPassOrder\t") for l in mgr.read_text(encoding="utf-8").splitlines()), "managed missing dep")

    # 2. Eight crafted malformed EH / illegal rethrow / endfinally / endfilter refusals + same-context RecoveryProbe!
    bad_leaf = compile_cs(runtime, out, "BadLeaf", BAD_LEAF_SOURCE, "library", [])
    bad_app = compile_cs(runtime, out, "BadEntry", BAD_APP_SOURCE, "library", [bad_leaf])
    names = [
        "BadRethrowOutside",
        "BadRethrowInFinally",
        "BadRethrowInFilter",
        "BadLeaveInFinally",
        "BadEndfinallyOutside",
        "BadOrphanEndfilter",
        "BadFilterNoEndfilter",
        "BadOverlapEh",
    ]
    info = locate_method_sections(runtime, out, bad_leaf, {f"BadLeaf.{n}" for n in names})
    require(len(info) == len(names), f"missing bad methods: {info}")
    base_bytes = bad_leaf.read_bytes()
    rec_vals = {"RecoveryProbe": [7, 10, 4, -2147483641, -2147483644]}

    def check_bad(label, method_name, patched_bytes, expect_status=3):
        copy = out / f"{label}.dll"
        copy.write_bytes(patched_bytes)
        vals = {method_name: [0, 0, 0, 0, 0], **rec_vals}
        cases = write_cases(out / f"{label}.tsv", "BadEntry", (method_name, "RecoveryProbe"), vals)
        log, disp, mgr = run_dual(hosts, (copy, facade, core), bad_app, cases, out, label, expect_rc=1)
        lines = log.splitlines()
        require("PASS BadEntry::RecoveryProbe 5" in lines, f"{label} RecoveryProbe failed:\n{log}")
        require(log.count(f"status={expect_status}") == 5, f"{label} expected 5 status={expect_status}:\n{log}")
        require(not any(l.startswith(f"PASS BadEntry::{method_name}") for l in lines), f"{label} unexpectedly passed")
        require(not any(f"BadEntry::{method_name}" in l for l in disp.read_text(encoding="utf-8").splitlines()), f"{label} ran dispatch")
        require(not any(l.startswith(f"BadEntry::{method_name}\t") for l in mgr.read_text(encoding="utf-8").splitlines()), f"{label} ran managed")

    # (a) rethrow (FE 1A) outside catch: overwrite `ldc.i4.1; add` (17 58) with `fe 1a`
    il_off, il_len, _, _ = info["BadLeaf.BadRethrowOutside"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\x17\x58", il_off, il_off + il_len)
    require(pos >= 0, "BadRethrowOutside patch site")
    buf[pos:pos + 2] = b"\xfe\x1a"
    check_bad("refusal_rethrow_outside_catch", "BadRethrowOutside", bytes(buf))

    # (b) rethrow (FE 1A) inside finally nested in catch: overwrite `ldc.i4.2; add` (18 58) inside finally
    il_off, il_len, _, _ = info["BadLeaf.BadRethrowInFinally"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\x18\x58", il_off, il_off + il_len)
    require(pos >= 0, "BadRethrowInFinally patch site")
    buf[pos:pos + 2] = b"\xfe\x1a"
    check_bad("refusal_rethrow_in_finally", "BadRethrowInFinally", bytes(buf))

    # (c) rethrow (FE 1A) inside filter: overwrite `ldc.i4.3; add` (19 58) inside filter
    il_off, il_len, _, _ = info["BadLeaf.BadRethrowInFilter"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\x19\x58", il_off, il_off + il_len)
    require(pos >= 0, "BadRethrowInFilter patch site")
    buf[pos:pos + 2] = b"\xfe\x1a"
    check_bad("refusal_rethrow_in_filter", "BadRethrowInFilter", bytes(buf))

    # (d) leave.s (DE 00) inside finally: overwrite `ldc.i4.5; add` (1B 58) inside finally with `de 00`
    il_off, il_len, sec_off, _ = info["BadLeaf.BadLeaveInFinally"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\x1b\x58", il_off, il_off + il_len)
    require(pos >= 0, "BadLeaveInFinally patch site")
    # Jump to ret right after endfinally (end of finally handler)
    end_rel = (il_off + il_len - 2) - (pos + 2)
    buf[pos:pos + 2] = bytes([0xde, end_rel & 0xff])
    check_bad("refusal_leave_in_finally", "BadLeaveInFinally", bytes(buf))

    # (e) endfinally (DC) outside finally: overwrite `ldc.i4.6` (1C) with `dc`
    il_off, il_len, _, _ = info["BadLeaf.BadEndfinallyOutside"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\x1c", il_off, il_off + il_len)
    require(pos >= 0, "BadEndfinallyOutside patch site")
    buf[pos] = 0xdc
    check_bad("refusal_endfinally_outside", "BadEndfinallyOutside", bytes(buf))

    # (f) orphaned endfilter (FE 11) inside try / before filter: overwrite `ldc.i4.7; add` (1D 58) with `fe 11`
    il_off, il_len, _, _ = info["BadLeaf.BadOrphanEndfilter"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\x1d\x58", il_off, il_off + il_len)
    require(pos >= 0, "BadOrphanEndfilter patch site")
    buf[pos:pos + 2] = b"\xfe\x11"
    check_bad("refusal_orphan_endfilter", "BadOrphanEndfilter", bytes(buf))

    # (g) filter not ending with endfilter: replace final `fe 11` with `00 00` (nop, nop)
    il_off, il_len, _, _ = info["BadLeaf.BadFilterNoEndfilter"]
    buf = bytearray(base_bytes)
    pos = buf.find(b"\xfe\x11", il_off, il_off + il_len)
    require(pos >= 0, "BadFilterNoEndfilter patch site")
    buf[pos:pos + 2] = b"\x00\x00"
    check_bad("refusal_filter_no_endfilter", "BadFilterNoEndfilter", bytes(buf))

    # (h) malformed overlapping EH clause: extend try length to overlap handler start!
    il_off, il_len, sec_off, _ = info["BadLeaf.BadOverlapEh"]
    buf = bytearray(base_bytes)
    require(sec_off > 0 and (buf[sec_off] & 0x40) == 0, "expected tiny EH section in BadOverlapEh")
    # Tiny clause: [4..6]=flags, [6..8]=TryOffset, [8]=TryLength, [9..11]=HandlerOffset, [11]=HandlerLength
    buf[sec_off + 8] = min(buf[sec_off + 8] + 2, il_len - int.from_bytes(buf[sec_off + 6:sec_off + 8], "little"))
    check_bad("refusal_malformed_eh_overlap", "BadOverlapEh", bytes(buf))


def verify(hosts, runtime, out):
    require(not out.is_relative_to(runtime), "output directory must be outside runtime")
    out.mkdir(parents=True)
    parse_events = find_parse_events()
    leaf, relay, app, expected = prepare(runtime, out)
    facade, core = runtime / RUNTIME, runtime / CORE
    tracked = [facade, core, leaf, relay, app, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in tracked}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii")

    # 1. Normal forward run on both hosts + linked_events audit.
    fwd_cases = write_cases(out / "forward.tsv", "CrossEhApp", METHODS, expected)
    fwd_log, _, fwd_mgr = run_dual(hosts, (leaf, relay, facade, core), app, fwd_cases, out, "normal", expect_rc=0)
    want_fwd = [f"PASS CrossEhApp::{m} 5" for m in METHODS] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"
    ]
    require(fwd_log.splitlines() == want_fwd, f"normal output mismatch:\n{fwd_log}")
    roots, mcount, ev = audit_traces(parse_events, fwd_mgr, hashes[leaf], hashes[relay])
    print(f"PASS normal dual-host: {len(METHODS)} methods, {5 * len(METHODS)} rows, "
          f"roots={roots}, managed={mcount}, throws={ev['throw']}, rethrows={ev['rethrow']}, suspends={ev['suspend']}",
          flush=True)

    # 2. Reversed load order + reversed method order on both hosts.
    rev_methods = tuple(reversed(METHODS))
    rev_cases = write_cases(out / "reverse.tsv", "CrossEhApp", rev_methods, expected)
    rev_log, _, rev_mgr = run_dual(hosts, (core, facade, relay, leaf), app, rev_cases, out, "reverse", expect_rc=0)
    want_rev = [f"PASS CrossEhApp::{m} 5" for m in rev_methods] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"
    ]
    require(rev_log.splitlines() == want_rev, f"reverse output mismatch:\n{rev_log}")
    audit_traces(parse_events, rev_mgr, hashes[leaf], hashes[relay])
    print(f"PASS reverse load+method order dual-host: {len(METHODS)} methods, {5 * len(METHODS)} rows", flush=True)

    # 3. Refusals + same-context RecoveryProbe (9 controls).
    verify_refusals(hosts, runtime, out, leaf, relay, app, expected)
    print("PASS 9 refusal + same-context RecoveryProbe controls (both hosts)", flush=True)

    # 4. Restored replay + input drift check.
    rest_log, _, _ = run_dual(hosts, (leaf, relay, facade, core), app, fwd_cases, out, "restored", expect_rc=0)
    require(rest_log == fwd_log, "restored output diverged from normal")
    require(all(digest(p) == h for p, h in hashes.items()), "input file drift detected")
    print("PASS cross-assembly ECMA-335 EH full suite", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve())
