using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public sealed class ClientError : Exception { }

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
            int tag = method.Module.Name == "LayerOrigin.dll" ? 1 :
                      method.Module.Name == "LayerRelay.dll" ? 2 :
                      method.Module.Name == "LayerEntry.dll" ? 3 :
                      method.Module.Name == "System.Private.CoreLib.dll" ? 4 : 5;
            // Include both the module tag and MethodDef, which is scoped to that module.
            value = unchecked((value * 157 + method.MetadataToken) * 11 + tag);
        }
        return value;
    }
    public static int Restore(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        try { return Origin.Raise(x); }
        catch (Exception e) when (callback(Edi.Capture(e)) > 0) { return Inspect(e) ^ 17; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Source(int x)
    {
        var callback = new Func<Edi, int>(Origin.Source);
        try { return Origin.Raise(x); }
        catch (Exception e) when (callback(Edi.Capture(e)) > 0) { return Inspect(e) ^ 17; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Swallow(int x)
    {
        var callback = new Func<Edi, int>(Origin.Swallow);
        try { return Origin.Raise(x); }
        catch (Exception e) when (callback(Edi.Capture(e)) > 0) { return Inspect(e) ^ 17; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Replace(int x)
    {
        var callback = new Func<Exception, int>(Origin.Replace);
        try { return Origin.Raise(x); }
        catch (Exception e) when (callback(e) == 0) { return Inspect(e) ^ 17; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int IsKnown(int x)
    {
        var callback = new Func<Exception, int>(Origin.IsKnown);
        try { return Origin.Raise(x); }
        catch (Exception e) when (callback(e) != 0) { return Inspect(e) ^ 17; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Same(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        Edi saved = null;
        try { return Origin.Raise(x); }
        catch (Exception e) when (callback(saved = Edi.Capture(e)) == 0) { return -71; }
        catch (Exception e)
        {
            if (e != saved.SourceException) return -73;
            int value = Inspect(e);
            try { return callback(saved); }
            catch (Exception last) { return unchecked(value * 7 + Inspect(last)); }
        }
    }

    public static int Again(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        try { return Origin.Raise(x); }
        catch (Exception first)
        {
            var saved = Edi.Capture(first);
            try { return callback(saved); }
            catch (Exception e) when (e == first && callback(saved) == 0) { return -77; }
            catch (Exception e) { return Inspect(e); }
        }
    }

    public static int Straight(int x)
    {
        var callback = new Func<int, int>(Origin.Raise);
        try { return callback(x); }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Guard(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        var original = new InvalidOperationException();
        try { throw original; }
        catch (Exception e) when (callback(Edi.Capture(e)) == -1) { return -31; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Caller(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        var initial = new ArgumentException();
        var saved = Edi.Capture(initial);
        try { return callback(saved); }
        catch (Exception e) when (e == initial && callback(saved) == -1) { return -32; }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Rethrow(int x)
    {
        var callback = new Func<Edi, int>(Origin.Rethrow);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return callback(Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -65 : Inspect(same); }
        }
    }

    public static int LocalCatch(int x)
    {
        var callback = new Func<Edi, int>(Origin.LocalCatch);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return callback(Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -65 : Inspect(same); }
        }
    }

    public static int LocalFinally(int x)
    {
        var callback = new Func<Edi, int>(Origin.LocalFinally);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return callback(Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -65 : Inspect(same); }
        }
    }

    public static int Fresh(int x)
    {
        var callback = new Func<int, int>(Origin.Fresh);
        try { return callback(x); }
        catch (Exception e) { return e.TargetSite != callback.Method ? -74 : Inspect(e); }
    }

    public static int ViaRethrow(int x)
    {
        var callback = new Func<Edi, int>(Origin.Rethrow);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Filter(callback, Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -67 : Inspect(same); }
        }
    }

    public static int ViaLocalFinally(int x)
    {
        var callback = new Func<Edi, int>(Origin.LocalFinally);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Filter(callback, Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -67 : Inspect(same); }
        }
    }

    public static int ViaSwallow(int x)
    {
        var callback = new Func<Edi, int>(Origin.Swallow);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Filter(callback, Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -67 : Inspect(same); }
        }
    }

    public static int ViaReplace(int x)
    {
        var callback = new Func<Exception, int>(Origin.Replace);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Observe(callback, e); }
            catch (Exception same) { return same != e ? -67 : Inspect(same); }
        }
    }

    public static int ViaIsKnown(int x)
    {
        var callback = new Func<Exception, int>(Origin.IsKnown);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Observe(callback, e); }
            catch (Exception same) { return same != e ? -67 : Inspect(same); }
        }
    }

    public static int ViaNested(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Nested(callback, new Func<Exception, int>(Origin.Replace), Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -67 : Inspect(same); }
        }
    }

    public static int FilterScalar(int x)
    {
        var callback = new Func<int, int>(Origin.Raise);
        try { return Relay.Scalar(callback, x); }
        catch (Exception e) { return Inspect(e); }
    }

    public static int Snapshot(int x)
    {
        var callback = new Func<Edi, int>(Origin.Snapshot);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return callback(Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -65 : Inspect(same); }
        }
    }

    public static int Any(int x)
    {
        var callback = new Func<Edi, int>(Origin.Any);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return callback(Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -65 : Inspect(same); }
        }
    }

    public static int Preserve(int x)
    {
        var first = new Func<Edi, int>(Origin.Restore);
        var next = new Func<Edi, int>(Origin.Snapshot);
        try { return Origin.Raise(x); }
        catch (Exception e)
        {
            try { return Relay.Preserve(first, next, Edi.Capture(e)); }
            catch (Exception same) { return same != e ? -97 : Inspect(same); }
        }
    }

    public static int Text(int x)
    {
        var callback = new Func<Exception, int>(Origin.Replace);
        var e = new InvalidOperationException();
        try { return Relay.Attach(callback, e); }
        catch (Exception same)
        {
            if (same != e || e.TargetSite != callback.Method) return -98;
            string text = e.StackTrace;
            return text.Contains("Relay.Attach(Func`2 callback, Exception e)") ? 51 : -99;
        }
    }

    public static int TextEdi(int x)
    {
        var callback = new Func<Edi, int>(Origin.Restore);
        var e = new InvalidOperationException();
        try { return Relay.Preserve(callback, callback, Edi.Capture(e)); }
        catch (Exception same)
        {
            if (same != e) return -100;
            return e.StackTrace.Contains("Relay.Preserve(Func`2 raise, Func`2 filter, ExceptionDispatchInfo saved)") ? 52 : -101;
        }
    }

    public static int LocalKind(int x)
    {
        var callback = new Func<Exception, int>(Origin.Replace);
        var e = new ClientError();
        try { return Relay.Attach(callback, e); }
        catch (ClientError same) { return same == e ? Inspect(same) : -102; }
    }

    public static int TextAction(int x)
    {
        var callback = new Action<int>(Origin.Signal);
        try { return Relay.Notify(callback, x); }
        catch (Exception e)
        {
            if (e.TargetSite != callback.Method || e.Source != "LayerOrigin") return -103;
            return e.StackTrace.Contains("Relay.Notify(Action`1 callback, Int32 x)") ? 53 : -104;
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
        foreach (var type in new[] { typeof(Origin), typeof(Relay), typeof(Entry) })
        {
            var flags = System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Static;
            foreach (var m in type.GetMethods(flags))
            {
                var body = m.GetMethodBody();
                if (body == null) continue;
                Console.Error.WriteLine(string.Join("\t", "Body", type.Name, m.Name,
                    m.MetadataToken.ToString("X8"), Convert.ToHexString(body.GetILAsByteArray()),
                    Convert.ToHexString(m.Module.ResolveSignature(m.MetadataToken))));
            }
        }
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Restore), Restore);
        Write(nameof(Source), Source);
        Write(nameof(Swallow), Swallow);
        Write(nameof(Replace), Replace);
        Write(nameof(IsKnown), IsKnown);
        Write(nameof(Same), Same);
        Write(nameof(Again), Again);
        Write(nameof(Straight), Straight);
        Write(nameof(Guard), Guard);
        Write(nameof(Caller), Caller);
        Write(nameof(Rethrow), Rethrow);
        Write(nameof(LocalCatch), LocalCatch);
        Write(nameof(LocalFinally), LocalFinally);
        Write(nameof(Fresh), Fresh);
        Write(nameof(ViaRethrow), ViaRethrow);
        Write(nameof(ViaLocalFinally), ViaLocalFinally);
        Write(nameof(ViaSwallow), ViaSwallow);
        Write(nameof(ViaReplace), ViaReplace);
        Write(nameof(ViaIsKnown), ViaIsKnown);
        Write(nameof(ViaNested), ViaNested);
        Write(nameof(FilterScalar), FilterScalar);
        Write(nameof(Snapshot), Snapshot);
        Write(nameof(Any), Any);
        Write(nameof(Preserve), Preserve);
        Write(nameof(Text), Text);
        Write(nameof(TextEdi), TextEdi);
        Write(nameof(LocalKind), LocalKind);
        Write(nameof(TextAction), TextAction);
    }
}
