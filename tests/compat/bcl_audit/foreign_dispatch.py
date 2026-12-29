"""TASK-030. Carry one exception and its EDI across two user libraries.

python -B tests/compat/bcl_audit/foreign_dispatch.py --hosts HOSTS --runtime FX --out NEW
Windows x64, .NET 10.0.14, SDK 10.0.403. Run the same assemblies on both
hosts. Preserve raw JIT expression offsets and check actual interpreter sites.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from foreign_string_events import CONTAINS, EQUAL, UNEQUAL, checked_events
from scalar_cases import framework, reference

INPUTS = (0, 1, -1, -2147483648, 2147483647)

LEAF = r"""using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Leaf
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Hit(int x)
    {
        if (x == int.MaxValue) return 17;
        if (x == int.MinValue) return 1 / unchecked(x - int.MinValue);
        throw null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static Edi Get(int x)
    {
        try { Hit(x); }
        catch (Exception e) { return Edi.Capture(e); }
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fire(Edi saved)
    {
        if (saved == null) return 17;
        saved.Throw();
        return -1;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Reset(Exception e)
    {
        throw e;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Local(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            Edi.Capture(e).Throw();
            throw;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bang(Edi saved)
    {
        saved.Throw();
        return -1;
    }
}"""

BRIDGE = r"""using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Bridge
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Hit(int x)
    {
        try { return Leaf.Hit(x); }
        catch (Exception e)
        {
            if (x == -1)
            {
                Exception same = e;
                throw same;
            }
            throw;
        }
    }

    public static int Catch(int x)
    {
        try { return Leaf.Hit(x); }
        catch (Exception e)
        {
            Edi.Capture(e).Throw();
            throw;
        }
    }

    public static int Local(int x) => Leaf.Local(x);
    public static Edi Get(int x) => Leaf.Get(x);
    public static int Fire(Edi saved) => Leaf.Fire(saved);

    public static int Relay(int x)
    {
        var saved = Leaf.Get(x);
        return Leaf.Fire(saved);
    }

    public static int Filter(int x)
    {
        Edi saved = null;
        try { return Leaf.Hit(x); }
        catch (Exception e) when ((saved = Edi.Capture(e)) != null && x != 1)
        {
            if (saved.SourceException != e) return -9;
            if (x < 0) return Leaf.Fire(saved);
            saved.Throw();
            throw;
        }
    }

    public static int Observe(int x)
    {
        try { return Leaf.Hit(x); }
        catch (Exception e)
        {
            if (x <= 0 && e.Source == null) return -8;
            if (x == 1 && e.TargetSite == null) return -7;
            return Leaf.Reset(e);
        }
    }

    public static int InFilter(int x)
    {
        try { return Hit(x); }
        catch (Exception e) when (Leaf.Fire(Edi.Capture(e)) == x) { return -1; }
    }

    public static int Static(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            Edi.Throw(e);
            throw;
        }
    }

    public static int Reenter(int x)
    {
        try
        {
            try { return Hit(x); }
            catch (Exception e) when (Leaf.Fire(Edi.Capture(e)) == x) { return -3; }
        }
        catch (Exception e)
        {
            var saved = Edi.Capture(e);
            if (x > 0) return Leaf.Fire(saved);
            if (x < 0) throw;
            Exception same = e;
            throw same;
        }
    }

    public static int Null(int x)
    {
        Edi saved = null;
        try
        {
            if (x < 0) return Leaf.Bang(saved);
            saved = Edi.Capture(null);
        }
        catch (Exception e) { return Leaf.Fire(Edi.Capture(e)); }
        return -1;
    }

    public static int Cached(int x)
    {
        try { return Leaf.Hit(x); }
        catch (Exception e) when (x < 0 && e.TargetSite != null || x >= 0 && e.Source != null)
        {
            Exception same = e;
            throw same;
        }
    }
}"""

APP = r"""using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Entry
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Hit(int x)
    {
        try { return Bridge.Hit(x); }
        catch (Exception e) when (x == 1)
        {
            Exception same = e;
            throw same;
        }
    }

    private static int View(Exception e)
    {
        var frame = new StackTrace(e);
        int site = e.TargetSite.Name == "Hit" ? 1 : e.TargetSite.Name == "Reset" ? 2 : 3;
        int source = e.Source == "DispatchLeaf" ? 1 : e.Source == "DispatchBridge" ? 2 :
                     e.Source == "DispatchApp" ? 3 : 4;
        int match = frame.GetFrame(0).GetMethod().MetadataToken == e.TargetSite.MetadataToken ? 1 : 2;
        return site * 1000 + source * 100 + match * 10 + frame.FrameCount;
    }

    public static int Original(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            if (trace.FrameCount < 4) return View(e);
            var first = trace.GetFrame(0).GetMethod();
            var middle = trace.GetFrame(1).GetMethod();
            var local = trace.GetFrame(2).GetMethod();
            if (first.MetadataToken != middle.MetadataToken || middle.MetadataToken != local.MetadataToken) return -1;
            if (first == middle || first == local || middle == local) return -2;
            if (first != e.TargetSite) return -3;
            if (ReferenceEquals(first, middle)) return -4;
            if (ReferenceEquals(first, local)) return -5;
            if (ReferenceEquals(middle, local)) return -6;
            return View(e);
        }
    }

    public static int Caller(int x)
    {
        Edi saved = null;
        try
        {
            try { return Hit(x); }
            catch (Exception e) when ((saved = Edi.Capture(e)) != null && e == saved.SourceException)
            {
                saved.Throw();
                throw;
            }
        }
        catch (Exception e) when (e == saved.SourceException) { return View(e); }
    }

    public static int Rethrow(int x)
    {
        try
        {
            try { return Hit(x); }
            catch (Exception e) when (View(e) != 0)
            {
                var saved = Edi.Capture(e);
                try { saved.Throw(); }
                catch (Exception same)
                {
                    if (same != e) return -2;
                    if (x == 0) throw;
                    Exception reset = same;
                    throw reset;
                }
            }
        }
        catch (Exception e) { return View(e); }
        return -1;
    }

    public static int BridgeCapture(int x)
    {
        try { return Bridge.Catch(x); }
        catch (Exception e) { return View(e); }
    }

    public static int LeafCapture(int x)
    {
        try { return Bridge.Local(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Through(int x)
    {
        try { return Bridge.Relay(x); }
        catch (Exception e) { return View(e); }
    }
    public static int Pass(int x)
    {
        var saved = Bridge.Get(x);
        if (saved == null) return 17;
        try { return Bridge.Fire(saved); }
        catch (Exception e) when (e == saved.SourceException) { return View(e); }
    }

    public static int Filter(int x)
    {
        try { return Bridge.Filter(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Observe(int x)
    {
        try { return Bridge.Observe(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Fresh(int x)
    {
        Exception source = new InvalidOperationException();
        var saved = Edi.Capture(source);
        try { return Bridge.Fire(x == int.MaxValue ? null : saved); }
        catch (Exception e) when (e == source)
        {
            var trace = new StackTrace(e);
            if (e.TargetSite != trace.GetFrame(0).GetMethod()) return -11;
            if (e.TargetSite.Name != "Throw" || e.Source != "System.Private.CoreLib") return -12;
            if (trace.GetFrame(1).GetMethod().Name != "Fire") return -13;
            return trace.FrameCount;
        }
    }

    public static int Repeat(int x)
    {
        try { return Hit(x); }
        catch (Exception original)
        {
            var saved = Edi.Capture(original);
            try { saved.Throw(); }
            catch (Exception first)
            {
                var trace = new StackTrace(first);
                var site = trace.GetFrame(0).GetMethod();
                if (first != original || first.TargetSite != site) return -1;
                try { saved.Throw(); }
                catch (Exception second)
                {
                    var after = new StackTrace(second);
                    if (after.FrameCount != trace.FrameCount || second.TargetSite != site) return -2;
                    if (after.GetFrame(0).GetMethod() != site) return -3;
                    if (after.GetFrame(after.FrameCount-2).GetMethod().Name != "Throw") return -4;
                    return View(second);
                }
            }
        }
        return -9;
    }

    public static int Clash(int x)
    {
        try
        {
            try { return Hit(x); }
            catch (Exception original) when (Reenter(original, x)) { return -1; }
        }
        catch (Exception e) { return View(e); }
    }

    private static bool Reenter(Exception e, int x)
    {
        var saved = Edi.Capture(e);
        try { saved.Throw(); }
        catch (Exception nested) when (x == 1) { return nested.Source == null; }
        catch (Exception nested) when (x == -1) { return nested.TargetSite == null; }
        return true;
    }

    public static int Mutate(int x)
    {
        try { return Hit(x); }
        catch (Exception source)
        {
            var saved = Edi.Capture(source);
            var origin = new StackTrace(source).GetFrame(0).GetMethod();
            try { Exception copy = source; throw copy; }
            catch (Exception reset)
            {
                if (x == 0 && reset.Source == null) return -3;
                if (x == 1 && reset.TargetSite == null) return -4;
                try { saved.Throw(); }
                catch (Exception restored)
                {
                    if (new StackTrace(restored).GetFrame(0).GetMethod() != origin) return -5;
                    return View(restored);
                }
            }
        }
        return -1;
    }

    public static int LinkedInside(int x)
    {
        try { return Bridge.Relay(x); }
        catch (Exception source)
        {
            var saved = Edi.Capture(source);
            try { saved.Throw(); }
            catch (Exception restored)
            {
                var trace = new StackTrace(restored);
                var original = trace.GetFrame(0).GetMethod();
                var first = trace.GetFrame(2).GetMethod();
                var last = trace.GetFrame(trace.FrameCount - 2).GetMethod();
                if (first.Name != "Throw" || first != last) return -1;
                if (source != restored || source.TargetSite != original) return -2;
                if (trace.GetFrame(1).GetMethod().Name != "Get" ||
                    trace.GetFrame(3).GetMethod().Name != "Fire" ||
                    trace.GetFrame(4).GetMethod().Name != "Relay") return -3;
                return View(restored);
            }
        }
        return -4;
    }

    public static int SameDef(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            if (trace.FrameCount < 4) return View(e);
            var a = trace.GetFrame(0).GetMethod();
            var b = trace.GetFrame(1).GetMethod();
            var c = trace.GetFrame(2).GetMethod();
            if (a.HasSameMetadataDefinitionAs(b) || b.HasSameMetadataDefinitionAs(c)) return -1;
            if (!a.HasSameMetadataDefinitionAs(e.TargetSite)) return -2;
            return View(e);
        }
    }

    public static int Reused(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            var original = t.GetFrame(0).GetMethod();
            var saved = Edi.Capture(e);
            try
            {
                try { return Hit(x); }
                catch (Exception other)
                {
                    if (original != other.TargetSite || !ReferenceEquals(original, other.TargetSite)) return -1;
                    saved.Throw();
                    throw;
                }
            }
            catch (Exception restored)
            {
                if (restored.TargetSite != original || restored != e) return -2;
                return View(restored);
            }
        }
    }

    public static int Different(int x)
    {
        try { return Bridge.Hit(0); }
        catch (Exception a)
        {
            var first = a.TargetSite;
            var capture = Edi.Capture(a);
            try { return Hit(x); }
            catch (Exception b)
            {
                var second = b.TargetSite;
                if (first.MetadataToken != second.MetadataToken) return -1;
                if (ReferenceEquals(first, second) != (first == second)) return -2;
                try { capture.Throw(); }
                catch (Exception restored)
                {
                    if (!ReferenceEquals(first, restored.TargetSite)) return -3;
                    if (b == restored || b.Source == null) return -4;
                    return View(restored) * 10 + (restored.TargetSite == second ? 1 : 2);
                }
            }
        }
        return -5;
    }

    public static int InFilter(int x)
    {
        try { return Bridge.InFilter(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Reenter(int x)
    {
        try { return Bridge.Reenter(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Static(int x)
    {
        try { return Bridge.Static(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Null(int x)
    {
        try { return Bridge.Null(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Cached(int x)
    {
        try { return Bridge.Cached(x); }
        catch (Exception e) { return View(e); }
    }

    public static int Guard(int x)
    {
        try
        {
            if (x == 0) Edi.Capture(null);
            else if (x == 1) Edi.Throw(null);
            else if (x == -1) Edi.SetCurrentStackTrace(null);
            else if (x < 0) Edi.SetRemoteStackTrace(null, "remote");
            else Edi.SetRemoteStackTrace(new Exception(), null);
            return -1;
        }
        catch (ArgumentNullException e)
        {
            var trace = new StackTrace(e);
            if (e.TargetSite != trace.GetFrame(0).GetMethod()) return -2;
            if (e.TargetSite.Name != "Throw" || e.Source != "System.Private.CoreLib") return -3;
            if (x == 0 || x == 1)
            {
                var capture = trace.GetFrame(1).GetMethod();
                if (capture == e.TargetSite || capture.Name != "Capture") return -4;
                if (x == 1 && trace.GetFrame(2).GetMethod() == e.TargetSite) return -5;
            }
            if (trace.GetFrame(trace.FrameCount - 1).GetMethod().Name != "Guard") return -6;
            return trace.FrameCount;
        }
    }

    public static int GuardText(int x)
    {
        try
        {
            if (x == 0) Edi.Capture(null);
            else if (x == 1) Edi.Throw(null);
            else return Bridge.Null(x);
            return -1;
        }
        catch (Exception e)
        {
            var text = e.StackTrace;
            int title = text.Contains("System.ArgumentNullException.Throw(String paramName)") ? 100 : 0;
            int capture = text.Contains("ExceptionDispatchInfo.Capture(Exception source)") ? 10 : 0;
            int argument = text.Contains("Leaf.Fire(ExceptionDispatchInfo saved)") ? 1 : 0;
            return title + capture + argument;
        }
    }

    public static int GuardToken(int x)
    {
        try { Edi.Throw(null); }
        catch (ArgumentNullException e)
        {
            var trace = new StackTrace(e);
            return trace.GetFrame(x == 0 ? 0 : x == 1 ? 1 : 2).GetMethod().MetadataToken;
        }
        return -1;
    }

    public static int GuardOffset(int x)
    {
        try { Edi.Throw(null); }
        catch (ArgumentNullException e)
        {
            var trace = new StackTrace(e);
            return trace.GetFrame(x == 0 ? 0 : x == 1 ? 1 : 2).GetILOffset();
        }
        return -1;
    }

    public static int GuardReplay(int x)
    {
        try
        {
            if (x == 0) Edi.Capture(null);
            else Edi.Throw(null);
            return -1;
        }
        catch (ArgumentNullException original)
        {
            var site = original.TargetSite;
            var before = new StackTrace(original);
            if (before.GetFrame(0).GetMethod() != site) return -2;
            if (!before.GetFrame(0).HasILOffset() || !before.GetFrame(1).HasILOffset()) return -3;
            var saved = Edi.Capture(original);
            try { return Leaf.Fire(saved); }
            catch (Exception replay)
            {
                if (saved.SourceException != replay || replay.TargetSite != site) return -4;
                var after = new StackTrace(replay);
                if (after.GetFrame(0).GetMethod() != site) return -5;
                if (after.GetFrame(0).GetILOffset() != before.GetFrame(0).GetILOffset()) return -6;
                if (after.GetFrame(1).GetILOffset() != before.GetFrame(1).GetILOffset()) return -7;
                return 10 * before.FrameCount + after.FrameCount;
            }
        }
    }

    public static int LinkedToken(int x)
    {
        try { return Bridge.Null(x); }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            if (x < 0 && e.TargetSite.Name != "Bang") return -1;
            if (x >= 0 && e.TargetSite.Name != "Throw") return -2;
            if (e.TargetSite != trace.GetFrame(0).GetMethod()) return -3;
            return e.TargetSite.MetadataToken;
        }
    }

    private static void Write(string name, Converter<int, int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.Public |
            System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Static;
        foreach (var owner in new[] { typeof(Entry), typeof(Bridge), typeof(Leaf) })
            if (owner.GetMethod("Hit", flags).MetadataToken != 0x06000001) throw new Exception();
        var guard = typeof(ArgumentNullException).GetMethod("Throw", flags, null, [typeof(string)], null);
        var capture = typeof(Edi).GetMethod("Capture", [typeof(Exception)]);
        var direct = typeof(Edi).GetMethod("Throw", [typeof(Exception)]);
        foreach (var method in new[] { guard, capture, direct, typeof(Leaf).GetMethod("Bang") })
        {
            Console.Error.WriteLine(method.DeclaringType.FullName + "." + method.Name + "\t" +
                method.MetadataToken + "\t" + Convert.ToHexString(method.GetMethodBody().GetILAsByteArray()));
        }
        Write(nameof(Original), Original);
        Write(nameof(Caller), Caller);
        Write(nameof(Rethrow), Rethrow);
        Write(nameof(BridgeCapture), BridgeCapture);
        Write(nameof(LeafCapture), LeafCapture);
        Write(nameof(Through), Through);
        Write(nameof(Pass), Pass);
        Write(nameof(Filter), Filter);
        Write(nameof(Observe), Observe);
        Write(nameof(Fresh), Fresh);
        Write(nameof(Repeat), Repeat);
        Write(nameof(Clash), Clash);
        Write(nameof(Mutate), Mutate);
        Write(nameof(LinkedInside), LinkedInside);
        Write(nameof(SameDef), SameDef);
        Write(nameof(Reused), Reused);
        Write(nameof(Different), Different);
        Write(nameof(InFilter), InFilter);
        Write(nameof(Reenter), Reenter);
        Write(nameof(Static), Static);
        Write(nameof(Null), Null);
        Write(nameof(Cached), Cached);
        Write(nameof(Guard), Guard);
        Write(nameof(GuardText), GuardText);
        Write(nameof(GuardReplay), GuardReplay);
        Write(nameof(GuardToken), GuardToken);
        Write(nameof(LinkedToken), LinkedToken);
        Write(nameof(GuardOffset), GuardOffset);
    }
}"""


# View returns the site class, source assembly, agreement of the raw method
# tokens, and frame count. The same RID exists in all three modules. Explicit
# MethodBase, SameMetadataDefinition and reference comparisons guard this.
EXPECTED = {
    "Original": (1114, 1312, 1213, 1114, 17),
    "Caller": (1116, 1314, 1215, 1116, 17),
    "Rethrow": (1116, 1321, 1221, 1121, 17),
    "BridgeCapture": (1115, 1115, 1115, 1115, 17),
    "LeafCapture": (1116, 1116, 1116, 1116, 17),
    "Through": (1116, 1116, 1116, 1116, 17),
    "Pass": (1116, 1116, 1116, 1116, 17),
    "Filter": (1115, 1113, 1116, 1116, 17),
    "Observe": (1123, 1123, 1123, 1123, 17),
    "Fresh": (4, 4, 4, 4, 17),
    "Repeat": (1116, 1314, 1215, 1116, 17),
    "Clash": (1117, 1314, 1215, 1117, 17),
    "Mutate": (3326, 3324, 1215, 1116, 17),
    "LinkedInside": (1118, 1118, 1118, 1118, 17),
    "SameDef": (1114, 1312, 1213, 1114, 17),
    "Reused": (1116, 1314, 1215, 1116, 17),
    "Different": (11151, 11152, 11152, 11151, 17),
    "InFilter": (1117, 1117, 1216, 1117, 17),
    "Reenter": (3212, 1120, 1216, 1117, 17),
    "Static": (1117, 1117, 1216, 1117, 17),
    "Null": (3417, 3417, 3116, 3116, 3417),
    "Cached": (1122, 1122, 1122, 1122, 17),
    "Guard": (3, 4, 3, 3, 3),
    "GuardText": (110, 110, 1, 1, 111),
    "GuardReplay": (36, 47, 47, 47, 47),
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    sdk = subprocess.check_output(["dotnet", "--version"], timeout=60)
    require(sdk.strip() == b"10.0.403", sdk)
    (out / "sdk.txt").write_bytes(sdk)
    props = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType></PropertyGroup>"
    leaf = build(out / "leaf", "DispatchLeaf", LEAF, props)
    bridge = build(out / "bridge", "DispatchBridge", BRIDGE, props + reference("DispatchLeaf", "leaf"))
    app = build(out / "app", "DispatchApp", APP,
                "<OutputType>Exe</OutputType>" + props + reference("DispatchBridge", "bridge"))
    for lib in (leaf, bridge):
        require(digest(lib) == digest(app.with_name(lib.name)), lib)
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", app], capture_output=True, timeout=120)
    raw = run.stdout.splitlines(keepends=True)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "definitions.tsv").write_bytes(run.stderr)
    require(run.returncode == 0, run.stderr)
    definitions = [row.split("\t") for row in run.stderr.decode().splitlines()]
    names = [row[0] for row in definitions]
    require(names == ["System.ArgumentNullException.Throw",
                      "System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture",
                      "System.Runtime.ExceptionServices.ExceptionDispatchInfo.Throw", "Leaf.Bang"], names)
    guard, capture, direct, bang = [int(row[1]) for row in definitions]
    require(len({guard, capture, direct}) == 3 and all((int(row[1]) >> 24) == 6 for row in definitions), definitions)
    expected = dict(EXPECTED, GuardToken=(guard, capture, direct, direct, direct),
                    LinkedToken=(guard, guard, bang, bang, guard))
    require(len(raw) == len(expected) + 1, raw)
    for row, (name, values) in zip(raw[:-1], expected.items(), strict=True):
        require(row.decode().split() == ["Entry", name, *map(str, values)], row)
    offsets = raw[-1].decode().split()
    require(offsets[:2] == ["Entry", "GuardOffset"] and len(offsets) == 7, offsets)
    for offset, i in zip(offsets[2:], [0, 1, 2, 2, 2], strict=True):
        require(0 <= int(offset) < len(bytes.fromhex(definitions[i][2])), offset)
    (out / "positive.tsv").write_bytes(b"".join(raw[:-1]))
    (out / "offsets.tsv").write_bytes(raw[-1])
    return leaf, bridge, app


def string_checks():
    # View encodes the site and source in the first two decimal digits.
    # Its two short-circuit chains use at most two and three comparisons.
    counts = Counter()
    for case, values in EXPECTED.items():
        for value in values:
            if value < 1000:
                continue
            if case == "Different":
                value //= 10
            site = value // 1000
            source = value // 100 % 10
            counts["Entry::" + case, EQUAL] += min(site, 2) + min(source, 3)
    # Rethrow's filter inspects the original exception once more.
    counts["Entry::Rethrow", EQUAL] += counts["Entry::Original", EQUAL]
    for case, amount in (("Fresh", 4 * 3), ("Repeat", 4), ("LinkedInside", 4 * 4),
                         ("Guard", 5 * 3 + 2), ("LinkedToken", 5)):
        counts["Entry::" + case, UNEQUAL] = amount
    counts["Entry::GuardText", CONTAINS] = 5 * 3
    return counts


def check_events(out, app, bridge, leaf, core):
    modules = {"Leaf": digest(leaf), "Bridge": digest(bridge)}
    entry = digest(app)
    require(len({entry, *modules.values()}) == 3, "expected distinct input images")
    calls, exits, suspended, resumed, faults = (Counter() for _ in range(5))
    for row in checked_events(out, app, core, string_checks()):
        root, source, caller, il, member, image, target, name, event = row
        require(modules.get(name.split("::")[0]) == image, row)
        if event == "enter":
            calls[row[:-1]] += 1
        elif event in ("return", "unwind"):
            exits[row[:-1]] += 1
        else:
            require((source, caller) == (image, target) and member == "00000000", row)
            if event == "suspend":
                suspended[row[:-1]] += 1
            elif event == "resume":
                resumed[row[:-1]] += 1
            else:
                require(event in ("throw", "rethrow"), row)
                faults[root, name, event] += 1
    require(calls == exits and suspended and suspended == resumed, "unbalanced linked trace")
    # The same RID is entered first from Entry.Hit and then from Bridge.Hit.
    for source, image, name in [(entry, modules["Bridge"], "Bridge::Hit"),
                                (modules["Bridge"], modules["Leaf"], "Leaf::Hit")]:
        matches = [count for row, count in calls.items()
                   if row[:3] == ("Entry::Original", source, "06000001")
                   and row[5:] == (image, "06000001", name)]
        require(matches == [5], (name, matches))
    for case, method, count in [
        ("BridgeCapture", "Bridge::Catch", 4), ("LeafCapture", "Leaf::Local", 4),
        ("Through", "Leaf::Fire", 4), ("Pass", "Leaf::Fire", 4),
        ("Filter", "Bridge::Filter", 1), ("Filter", "Leaf::Fire", 2),
        ("InFilter", "Leaf::Fire", 4), ("Static", "Bridge::Static", 4),
        ("Null", "Bridge::Null", 3), ("Null", "Leaf::Fire", 5),
    ]:
        require(faults["Entry::" + case, method, "throw"] == count, (case, method, count))
    require(faults["Entry::Original", "Bridge::Hit", "rethrow"] == 3, "missing throw; origin")

    # Check that the service is visible as such and never as a CoreLib entry.
    events = [row.split("\t") for row in (out / "dispatch.tsv").read_text(encoding="utf-8").splitlines()]
    services = Counter()
    for i, row in enumerate(events):
        if not row[0].startswith(("Bridge::", "Leaf::")) or not 0x10000 <= int(row[2], 16) < 0x20000:
            continue
        call = events[i - 1]
        require(i and call[:2] == row[:2] and call[4:] == row[4:] and call[3].startswith("0A"), (call, row))
        if row[3] in ("00000011", "00000012", "00000013", "00000014"):
            require(call[2] == ("28" if row[3] in ("00000011", "00000013") else "6F"), (call, row))
            services[row[0], row[3]] += 1
    for name, service, expected in [
        ("Bridge::Catch", "00000011", 4), ("Bridge::Catch", "00000012", 4),
        ("Bridge::Filter", "00000011", 4), ("Bridge::Filter", "00000014", 3),
        ("Bridge::Filter", "00000012", 1), ("Bridge::Static", "00000013", 4),
        ("Leaf::Get", "00000011", 12),
    ]:
        require(services[name, service] == expected, (name, service, expected))



def exception_slots(image):
    # This SDK uses a one-byte Class coded index for both types. Infer each
    # from the paired Get(int) and Capture(Exception) signatures in this image.
    data = image.read_bytes()
    matches = [(edi, error) for edi in range(5, 128, 4) for error in range(5, 128, 4)
               if edi != error and bytes([5, 0, 1, 18, edi, 8]) in data
               and bytes([6, 0, 1, 18, edi, 18, error]) in data]
    require(len(matches) == 1, (image, matches))
    return matches[0]


def check_rejections(plain, audit, leaf, bridge, app, fx, out):
    # Identical bytes in distinct modules can be different types. In this
    # fixture, the Leaf and Bridge RIDs for Exception and EDI are swapped.
    require(exception_slots(leaf) == exception_slots(bridge)[::-1], "expected distinct TypeRef scopes")
    rows = {row.split(b"\t")[1].decode(): row
            for row in (out / "positive.tsv").read_bytes().splitlines(keepends=True)}
    for image, case, mode in [
        (leaf, "Through", "signature"), (leaf, "LeafCapture", "capture"), (leaf, "LeafCapture", "owner"),
        (bridge, "Pass", "signature"), (bridge, "BridgeCapture", "capture"), (bridge, "Filter", "owner"),
        (app, "Pass", "signature"), (app, "Caller", "capture"), (app, "Pass", "owner"),
    ]:
        folder = out / (image.stem + "-" + mode)
        folder.mkdir()
        cases = folder / "cases.tsv"
        cases.write_bytes(rows[case])
        edi, error = exception_slots(image)
        old, new = {
            "signature": (bytes([5, 0, 1, 18, edi, 8]), bytes([5, 0, 1, 18, error, 8])),
            "capture": (bytes([6, 0, 1, 18, edi, 18, error]), bytes([6, 0, 1, 18, edi, 18, edi])),
            "owner": (b"ExceptionDispatchInfo\0", b"ExceptionDispatchInf0\0"),
        }[mode]
        data = image.read_bytes()
        require(data.count(old) == 1, (image, mode))
        changed = folder / image.name
        changed.write_bytes(data.replace(old, new))
        a, b, c = [changed if p == image else p for p in (leaf, bridge, app)]
        code, log = run_hosts(plain, audit, [a, b, *fx], c, cases, folder)
        errors = [row for row in log if " status=" in row]
        expected = [f"Entry::{case} input={x} expected={value} actual=-2147483648 status=5"
                    for x, value in zip(INPUTS, rows[case].decode().split()[2:], strict=True)]
        require(code == 1 and errors == expected, (mode, case, log))
        require(not (folder / "dispatch.tsv").read_bytes() and not (folder / "managed.tsv").read_bytes(),
                (mode, case, "unexpected execution before rejection"))


def check_offsets(plain, audit, images, app, out):
    folder = out / "offsets"
    folder.mkdir()
    cases = out / "offsets.tsv"
    code, log = run_hosts(plain, audit, images, app, cases, folder)
    # The guard raises at throw. Capture is suspended at its ThrowIfNull
    # call, and the wrapper at its Capture call. The JIT can map both calls
    # to the start of the expression. Preserve all raw reference positions.
    definition = (out / "definitions.tsv").read_text(encoding="utf8").splitlines()
    guard, capture, wrapper = [bytes.fromhex(row.split()[2]) for row in definition[:3]]
    require(guard[:2] == b"\x02\x73" and len(guard) == 7 and guard[-1] == 0x7a, guard)
    require(capture[:2] == b"\x02\x72" and capture[6] == 0x28 and capture[11:13] == b"\x02\x73", capture)
    require(wrapper[:2] == b"\x02\x28" and
            int.from_bytes(wrapper[2:6], "little") == int(definition[1].split()[1]), wrapper)
    positions = [len(guard) - 1, 6, 1, 1, 1]
    expected = [f"Entry::GuardOffset input={x} expected={value} actual={il} status=0"
                for x, value, il in zip(INPUTS, cases.read_text(encoding="utf8").split()[2:], positions, strict=True)
                if int(value) != il]
    require(code == 1 and len(expected) == 4 and
            log == ["NovaCLR priority methods=1 rows=5 exceptions=0", *expected], log)
    return len(expected)


def verify(hosts, runtime, out):
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    fx = framework(runtime)
    leaf, bridge, app = (out / lib.lower() / "bin/Release/net10.0" / f"Dispatch{lib}.dll"
                         for lib in ("Leaf", "Bridge", "App"))
    positive = out / "positive.tsv"
    inputs = [leaf, bridge, app, plain, audit, *fx, positive, out / "definitions.tsv",
              out / "offsets.tsv", out / "oracle.tsv"]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf-8")
    images = [leaf, bridge, *fx]
    names = [row.split("\t")[1] for row in positive.read_text(encoding="utf-8").splitlines()]
    expected = [f"PASS Entry::{name} 5" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
    result = run_hosts(plain, audit, images, app, positive, out)
    require(result == (0, expected), result)
    check_events(out, app, bridge, leaf, fx[1])
    check_rejections(plain, audit, leaf, bridge, app, fx, out)
    differences = check_offsets(plain, audit, images, app, out)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    print(f"Both hosts matched {len(names) * 5} values, 45 rejections, "
          f"raw offset differences={differences}, verified IL positions=5/5")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    output = options.out.resolve()
    prepare(output)
    verify(options.hosts.resolve(), options.runtime.resolve(), output)
