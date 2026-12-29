using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Entry
{
    public static int Direct(int x)
    {
        try { throw new West.Leaf("direct") { Value = x }; }
        catch (West.Base e) { return e.Message == "direct" && e.InnerException == null ? e.Value : -91; }
    }

    public static int Inner(int x)
    {
        var inner = new InvalidOperationException("inner");
        try { throw new West.Leaf("outer", inner) { Value = x }; }
        catch (West.Leaf e) when (e.InnerException == inner)
        {
            return e.Message == "outer" && e.GetBaseException() == inner && inner.Message == "inner" ? e.Value ^ 17 : -92;
        }
    }

    public static int Null(int x)
    {
        try { throw new West.Leaf(null, null); }
        catch (West.Leaf e)
        {
            return e.InnerException == null && e.Message == "Exception of type 'West.Leaf' was thrown." ? x ^ 9 : -93;
        }
    }

    public static int String(int x)
    {
        var callback = x < 0 ? new Func<string, int>(Origin.Message) : new Func<string, int>(Relay.Message);
        try { return callback("Метка 中文"); }
        catch (West.Leaf w) { return w.Message == "Метка 中文" && w.TargetSite == callback.Method ? w.Detail : -94; }
        catch (Exception e) { return e.Message == "Метка 中文" && e.TargetSite == callback.Method ? x ^ 7 : -95; }
    }

    public static int Handle(int x)
    {
        var callback = x < 0 ? new Func<Exception, int>(Origin.Wrap) : new Func<Exception, int>(Relay.Wrap);
        var inner = new Exception("cause");
        try { return callback(inner); }
        catch (West.Leaf w) when (w.InnerException == inner) { return w.Message == "west" ? w.Detail : -96; }
        catch (Exception e) { return e.Message == "east" && e.InnerException == inner ? x ^ 13 : -97; }
    }

    public static int Unknown(int x)
    {
        var callback = x < 0 ? new Func<int, int>(Origin.Bare) : new Func<int, int>(Relay.Bare);
        return Relay.Observe(callback, x);
    }

    public static int Observe(int x)
    {
        return Relay.Observe(new Func<int, int>(Origin.Parcel), x);
    }

    public static int Parcel(int x)
    {
        var callback = new Func<int, int>(Origin.Parcel);
        try { return callback(x); }
        catch (West.Base) { return -98; }
        catch (Exception e)
        {
            return e.Message == "outer" && e.InnerException.Message == "cause" &&
                e.GetBaseException() == e.InnerException && e.TargetSite == callback.Method ? x ^ 27 : -99;
        }
    }

    public static int Forward(int x)
    {
        var callback = new Func<Exception, int>(Origin.Wrap);
        var inner = new Exception("cause");
        try { return Relay.Forward(callback, inner); }
        catch (West.Base) { return -103; }
        catch (Exception e) when (e.InnerException == inner)
        {
            return e.Message == "east" && e.TargetSite == callback.Method && e.Source == "LayerOrigin" ? x ^ 41 : -104;
        }
    }

    public static int Compose(int x)
    {
        var callback = new Func<Exception, int>(Relay.Wrap);
        var inner = new Exception("cause");
        try { return Relay.Compose(callback, inner); }
        catch (West.Base) { return -105; }
        catch (Exception e)
        {
            return e.Message == "relay" && e.Source == "LayerRelay" && e.TargetSite.Name == "Compose" &&
                e.InnerException.Message == "west" && e.InnerException.TargetSite == callback.Method &&
                e.GetBaseException() == inner ? x ^ 47 : -106;
        }
    }

    public static int Restore(int x)
    {
        var callback = new Func<Exception, int>(Relay.Wrap);
        var restore = new Func<Edi, int>(Origin.Restore);
        var inner = new Exception("deep");
        try { return callback(inner); }
        catch (West.Leaf w)
        {
            var saved = Edi.Capture(w);
            w.Detail += x;
            try { return restore(saved); }
            catch (West.Base b) when (b.InnerException == inner)
            {
                return b == w && b.Message == "west" && b.TargetSite == callback.Method &&
                    b.Source == "LayerRelay" && b.GetBaseException() == inner ? w.Detail : -107;
            }
        }
    }

    public static int Rethrow(int x)
    {
        var callback = new Func<Exception, int>(Relay.Wrap);
        var cause = new InvalidOperationException("origin");
        try { return Relay.Forward(callback, cause); }
        catch (West.Leaf e) when (e.InnerException == cause)
        {
            return e.Message == "west" && e.TargetSite == callback.Method && e.Source == "LayerRelay" &&
                e.GetBaseException() == cause && cause.Message == "origin" && e.Detail == 29 ? e.Value ^ x : -108;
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
        foreach (var type in new[] { typeof(Origin).Assembly.GetType("East.Base"), typeof(Origin).Assembly.GetType("East.Leaf"),
            typeof(West.Base), typeof(West.Leaf) })
        {
            Console.Error.WriteLine(string.Join("\t", "Type", type.Module.Name, type.FullName, type.MetadataToken.ToString("X8")));
            foreach (var ctor in type.GetConstructors())
                Console.Error.WriteLine(string.Join("\t", "Ctor", type.Module.Name, type.FullName,
                    ctor.MetadataToken.ToString("X8"), Convert.ToHexString(ctor.Module.ResolveSignature(ctor.MetadataToken)),
                    Convert.ToHexString(ctor.GetMethodBody().GetILAsByteArray())));
        }
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Direct), Direct);
        Write(nameof(Inner), Inner);
        Write(nameof(Null), Null);
        Write(nameof(String), String);
        Write(nameof(Handle), Handle);
        Write(nameof(Unknown), Unknown);
        Write(nameof(Observe), Observe);
        Write(nameof(Parcel), Parcel);
        Write(nameof(Forward), Forward);
        Write(nameof(Compose), Compose);
        Write(nameof(Restore), Restore);
        Write(nameof(Rethrow), Rethrow);
    }
}
