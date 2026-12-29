using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;
public static class Entry
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Inspect(Exception e)
    {
        var trace = new StackTrace(e);
        if (trace.FrameCount == 0 || trace.GetFrame(0).GetMethod() != e.TargetSite) return -51;
        int value = trace.FrameCount;
        for (int i = 0; i < trace.FrameCount; ++i)
        {
            var method = trace.GetFrame(i).GetMethod();
            int tag = method.Name == "Start" ? 1 : method.Name == "Replace" ? 2 :
                      method.Name == "Restore" ? 3 : method.Name == "Wrap" ? 4 :
                      method.Name == "Throw" ? 5 : method.Name == "Swallow" ? 6 :
                      method.Module.Name == "LayerRelay.dll" ? 7 : method.Module.Name == "LayerEntry.dll" ? 8 : 9;
            // Include both the module tag and MethodDef, which is scoped to that module.
            value = unchecked((value * 157 + method.MetadataToken) * 11 + tag);
        }
        return value;
    }
    public static int Replay(int x)
    {
        try { return Relay.Replay(x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int Retarget(int x)
    {
        try { return Relay.Retarget(x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int Filter(int x)
    {
        try { return Relay.Filter(x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int EscapingFilter(int x)
    {
        try { return Relay.EscapingFilter(x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int End(int x)
    {
        try { return Relay.End(x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int Observe(int x)
    {
        int seen = 0;
        try { return Relay.End(x); }
        catch (Exception e) when ((seen += new StackTrace(e).FrameCount) < 0) { return -81; }
        catch (Exception e) { return unchecked(Inspect(e) * 19 + seen); }
    }
    private static int Describe(Exception e)
    {
        var trace = new StackTrace(e);
        int value = trace.FrameCount * 100;
        value += e.Source == "LayerEntry" ? 30 : e.Source == "LayerRelay" ? 40 :
                 e.Source == "LayerOrigin" ? 50 : e.Source == "System.Private.CoreLib" ? 60 : 70;
        if (trace.FrameCount > 0 && trace.GetFrame(0).GetMethod() == e.TargetSite) value += 2;
        if (e.TargetSite.Name == "Replace") value += 1;
        return value;
    }
    public static int Cache(int x)
    {
        var e = new Exception();
        try { throw e; }
        catch(Exception same)
        {
            if (x < 0 && same.TargetSite.Name != "Cache") return -71;
            var prior = Edi.Capture(same);
            try { return Relay.Carry(prior, x); }
            catch(Exception second)
            {
                int old = Describe(second);
                try { return Origin.Replace(second); }
                catch(Exception third)
                {
                    return old * 1000 + Describe(third);
                }
            }
        }
    }
    public static int Snapshot(int x)
    {
        Edi saved = null;
        try { return Relay.End(x); }
        catch (Exception e) when ((saved = Edi.Capture(e)) == null) { return -60; }
        catch (Exception e)
        {
            if (saved.SourceException != e) return -62;
            try { return Relay.Carry(saved, x); }
            catch(Exception terminal) { return Inspect(terminal); }
        }
    }
    public static int Caller(int x)
    {
        try { return Relay.Filter(x); }
        catch(Exception current)
            when (Relay.ObserveCurrent(current,x) == -500)
        { return -82; }
        catch(Exception terminal) { return Inspect(terminal); }
    }
    public static int Current(int x)
    {
        try { return Relay.StackNow(new Exception(), x); }
        catch (Exception terminal) { return Describe(terminal); }
    }
    public static int Nested(int x)
    {
        try { return Relay.Replay(x); }
        catch (Exception e)
        {
            Edi outer = Edi.Capture(e);
            try
            {
                try { return Origin.Restore(outer); }
                catch (Exception a) when (a == outer.SourceException)
                {
                    var inner = Edi.Capture(a);
                    try { return Relay.Carry(inner,x); }
                    finally { if (x != -1) Origin.Restore(outer); }
                }
            }
            catch(Exception final)
            {
                return final != outer.SourceException ? -83 : Inspect(final);
            }
        }
    }
    public static int StaticGuard(int x)
    {
        var same = new Exception();
        try { return Relay.ObserveCurrent(same,x); }
        catch(Exception e) when (e == same)
        {
            try { return Relay.Carry(Edi.Capture(e), x); }
            catch(Exception final) { return Inspect(final); }
        }
    }
    public static int InspectText(int x)
    {
        try { return Relay.Replay(x); }
        catch (Exception e)
        {
            string trace = e.StackTrace;
            int count = 0;
            if (trace.Contains("Origin.Start")) count += 1;
            if (trace.Contains("Origin.Replace")) count += 2;
            if (trace.Contains("Origin.Restore")) count += 4;
            if (trace.Contains("Relay.Replay")) count += 8;
            if (trace.Contains("Entry.InspectText")) count += 16;
            if (trace.Contains("End of stack trace from previous location")) count += 32;
            if (trace.Contains("ExceptionDispatchInfo.Throw")) count += 64;
            return count;
        }
    }
    public static int Preserve(int x)
    {
        var e = new Exception();
        var saved = Edi.Capture(e);
        try { return Relay.Carry(saved, x); }
        catch (Exception first)
        {
            var prior = Edi.Capture(first);
            int value = Describe(first);
            try { return Origin.Replace(e); }
            catch (Exception)
            {
                try { return Relay.Carry(prior, x); }
                catch(Exception final) { return value * 1000 + Describe(final); }
            }
        }
    }
    public static int PlainLeave(int x)
    {
        try { return Relay.PlainLeave(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int Exceptional(int x)
    {
        try { return Relay.Exceptional(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchOnly(int x)
    {
        try { return Relay.CatchOnly(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchReturn(int x)
    {
        try { return Relay.CatchReturn(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchReplace(int x)
    {
        try { return Relay.CatchReplace(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchThrow(int x)
    {
        try { return Relay.CatchThrow(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int TwoCleanup(int x)
    {
        try { return Relay.TwoCleanup(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int Guarded(int x)
    {
        try { return Relay.Guarded(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchNested(int x)
    {
        try { return Relay.CatchNested(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int ThrowOwn(int x)
    {
        try { return Relay.ThrowOwn(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchFirst(int x)
    {
        try { return Relay.CatchFirst(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int Double(int x)
    {
        try { return Relay.Double(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CatchCaller(int x)
    {
        try { return Relay.CatchCaller(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CaptureLeave(int x)
    {
        try { return Relay.CaptureLeave(new Exception()); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CaptureInside(int x)
    {
        try { return Relay.CaptureInside(new Exception(), x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int ExternalFilter(int x)
    {
        try { return Relay.ExternalFilter(new Exception(), x); }
        catch (Exception e) { return Inspect(e); }
    }
    public static int CurrentTwice(int x)
    {
        var e = new Exception();
        try { return Relay.CurrentTwice(x == 1 ? null : e); }
        catch (ArgumentNullException fault) { return fault.ParamName == "source" ? 301 : -21; }
        catch (InvalidOperationException) { return e.StackTrace.Contains("Relay.CurrentTwice") ? 302 : -22; }
    }
    public static int Remote(int x)
    {
        var e = new Exception();
        var other = new Exception();
        if (x != -1) other.Source = "bridge marker";
        try { return Relay.Remote(x == 1 ? null : e, other); }
        catch (ArgumentNullException fault)
        {
            return fault.ParamName == "source" ? 401 : fault.ParamName == "stackTrace" ? 402 : -23;
        }
        catch (Exception seen)
        {
            if (seen != e || !seen.StackTrace.Contains("bridge marker")) return -24;
            return Describe(seen);
        }
    }
    public static int RemoteTwice(int x)
    {
        var e = new Exception();
        var other = new Exception {Source = "frozen"};
        try { return Relay.RemoteTwice(e, other); }
        catch (InvalidOperationException) { return e.StackTrace.Contains("frozen") ? 403 : -25; }
    }
    public static int Local(int x)
    {
        var e = new Exception();
        try
        {
            try { return x; }
            finally { throw e; }
        }
        catch (Exception seen)
        {
            return new StackTrace(seen).FrameCount;
        }
    }
    public static int LeaveOffset(int x)
    {
        try
        {
            if (x == 0) return Relay.ThrowOwn(new Exception());
            if (x == 1) return Relay.PlainLeave(new Exception());
            return Relay.Double(new Exception());
        }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            var at = x == int.MinValue ? trace.FrameCount-3 : trace.FrameCount-2;
            return trace.GetFrame(at).GetILOffset();
        }
    }
    public static int LeaveText(int x)
    {
        try { return Relay.PlainLeave(new Exception()); }
        catch (Exception e)
        {
            var text = e.StackTrace;
            return text.IndexOf("Relay.PlainLeave") == text.LastIndexOf("Relay.PlainLeave") ? 0 : 1;
        }
    }
    public static int LeaveOrdinal(int x)
    {
        try { return Relay.PlainLeave(new Exception()); }
        catch (Exception e)
        {
            var text = e.StackTrace;
            var first = text.IndexOf("Relay.PlainLeave", StringComparison.Ordinal);
            var last = text.LastIndexOf("Relay.PlainLeave", StringComparison.Ordinal);
            return first >= 0 && last > first ? 1 : 0;
        }
    }
    private static Exception last;
    private static void Write(string name, Converter<int,int> action)
    {
        int[] inputs = [0,1,-1,int.MinValue,int.MaxValue];
        int[] values = new int[inputs.Length];
        for (int i = 0; i < inputs.Length; ++i)
        {
            last = null;
            values[i] = action(inputs[i]);
            if (last == null) continue;
            int pos = 0;
            foreach (var frame in new StackTrace(last).GetFrames())
            {
                var m = frame.GetMethod();
                Console.Error.WriteLine(string.Join("\t", name, inputs[i], pos++, m.Module.Name,
                    m.Module.ModuleVersionId, m.DeclaringType.FullName, m.Name, m.MetadataToken.ToString("X8"),
                    frame.GetILOffset(), Convert.ToHexString(m.GetMethodBody().GetILAsByteArray())));
            }
        }
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", values));
    }
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Replay), Replay);
        Write(nameof(Retarget), Retarget);
        Write(nameof(Filter), Filter);
        Write(nameof(EscapingFilter), EscapingFilter);
        Write(nameof(End), End);
        Write(nameof(Observe), Observe);
        Write(nameof(Cache), Cache);
        Write(nameof(Snapshot), Snapshot);
        Write(nameof(Caller), Caller);
        Write(nameof(Current), Current);
        Write(nameof(Nested), Nested);
        Write(nameof(StaticGuard), StaticGuard);
        Write(nameof(InspectText), InspectText);
        Write(nameof(Preserve), Preserve);
        Write(nameof(PlainLeave), PlainLeave);
        Write(nameof(Exceptional), Exceptional);
        Write(nameof(CatchOnly), CatchOnly);
        Write(nameof(CatchReturn), CatchReturn);
        Write(nameof(CatchReplace), CatchReplace);
        Write(nameof(CatchThrow), CatchThrow);
        Write(nameof(TwoCleanup), TwoCleanup);
        Write(nameof(Guarded), Guarded);
        Write(nameof(CatchNested), CatchNested);
        Write(nameof(ThrowOwn), ThrowOwn);
        Write(nameof(CatchFirst), CatchFirst);
        Write(nameof(Double), Double);
        Write(nameof(CatchCaller), CatchCaller);
        Write(nameof(CaptureLeave), CaptureLeave);
        Write(nameof(CaptureInside), CaptureInside);
        Write(nameof(ExternalFilter), ExternalFilter);
        Write(nameof(CurrentTwice), CurrentTwice);
        Write(nameof(Remote), Remote);
        Write(nameof(RemoteTwice), RemoteTwice);
        Write(nameof(Local), Local);
        Write(nameof(LeaveOffset), LeaveOffset);
        Write(nameof(LeaveText), LeaveText);
        Write(nameof(LeaveOrdinal), LeaveOrdinal);
    }
}
