using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public class Local : Exception { public int Value; }

public static class Entry
{
    public static int Base(int x)
    {
        try { throw new East.Leaf(); }
        catch (West.Base) { return -101; }
        catch (East.Base) { return 51; }
    }

    public static int Fields(int x)
    {
        try { throw new East.Leaf { Value = x, Detail = 100 }; }
        catch (East.Leaf error) when (error.Value == x) { return error.Value ^ error.Detail; }
    }

    public static int Normal(int x)
    {
        try { return Origin.Bare(x); }
        catch (East.Base) { return 23; }
    }

    public static int Framework(int x)
    {
        var callback = new Func<int, int>(Origin.Bare);
        try { return callback(x); }
        catch (Exception e) { return e.Source == "LayerOrigin" && e.TargetSite == callback.Method ? 11 : -100; }
    }

    public static int Delegate(int x)
    {
        var callback = new Func<int, int>(Origin.Bare);
        try { return callback(x); }
        catch (West.Leaf) { return -103; }
        catch (East.Leaf) { return 33; }
    }

    public static int Forward(int x)
    {
        var callback = new Func<int, int>(Origin.Raise);
        try { return Relay.Forward(callback, x); }
        catch (East.Leaf e) { return e.Value ^ e.Detail; }
    }

    public static int Self(int x)
    {
        try { throw new Local { Value = x }; }
        catch (Local e) { return e.Value; }
    }

    public static int LocalBare(int x)
    {
        try { throw new Local(); }
        catch (Local) { return 81; }
    }

    public static int Raise(int x)
    {
        var callback = x < 0 ? new Func<int, int>(Origin.Raise) : new Func<int, int>(Relay.Raise);
        try { return callback(x); }
        catch (West.Leaf west) { return 2000 ^ west.Value ^ west.Detail; }
        catch (East.Leaf east) { return 3000 ^ east.Value ^ east.Detail; }
    }

    public static int Inside(int x)
    {
        var callback = x < 0 ? new Func<int, int>(Origin.Inside) : new Func<int, int>(Relay.Inside);
        try { return callback(x); }
        catch (West.Leaf west) { return 2000 ^ west.Value ^ west.Detail; }
        catch (East.Leaf east) { return 3000 ^ east.Value ^ east.Detail; }
    }

    public static int Bare(int x)
    {
        var callback = x < 0 ? new Func<int, int>(Origin.Bare) : new Func<int, int>(Relay.Bare);
        try { return callback(x); }
        catch (West.Leaf west) { return 2000 ^ west.Value ^ west.Detail; }
        catch (East.Leaf east) { return 3000 ^ east.Value ^ east.Detail; }
    }

    public static int Cascade(int x)
    {
        var callback = x < 0 ? new Func<int, int>(Origin.Raise) : new Func<int, int>(Relay.Raise);
        try { return Relay.Forward(callback, x); }
        catch (East.Leaf e) when (e.Value == x + 3) { return e.Detail + 7; }
        catch (East.Base b) { return b.Value + 13; }
    }

    public static int Nested(int x)
    {
        var callback = new Func<int, int>(Origin.Inside);
        var fault = new Func<int, int>(Relay.Raise);
        try { return callback(x); }
        catch (East.Leaf e) when ((e.Value += 3) != x && fault(e.Detail) == x) { return -104; }
        catch (West.Base) { return -105; }
        catch (East.Base b) { return b.Value; }
    }

    public static int Restore(int x)
    {
        var callback = new Func<int, int>(Origin.Inside);
        var restore = new Func<Edi, int>(Relay.Restore);
        try { return callback(x); }
        catch (West.Base wrong) when (wrong.Value == x) { return -106; }
        catch (East.Leaf e) when (e.Value == x && e.Detail == 43)
        {
            var capture = Edi.Capture(e);
            e.Detail += x;
            try { return restore(capture); }
            catch (East.Leaf f) when (f == e && f.Value == x)
            {
                return f == capture.SourceException && f.TargetSite == callback.Method && f.Source == "LayerOrigin"
                    ? f.Detail : -107;
            }
        }
    }

    public static int Siblings(int x)
    {
        var east = new Func<int, int>(Origin.Raise);
        var west = new Func<int, int>(Relay.Raise);
        try { return east(x); }
        catch (East.Leaf a)
        {
            a.Detail++;
            try { return west(a.Value + 4); }
            catch (East.Base) { return -108; }
            catch (West.Leaf b) when (b.Value == x + 4)
            {
                b.Detail += 3;
                return a.Detail ^ b.Detail ^ a.Value ^ b.Value;
            }
        }
    }

    public static int PrivateLeaf(int x)
    {
        var callback = new Func<int, int>(Origin.PrivateLeaf);
        try { return Relay.Forward(callback, x); }
        catch (East.Leaf) { return -109; }
        catch (West.Base) { return -110; }
        catch (East.Base b) { return b.Value; }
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
        foreach (var type in new[] { typeof(East.Base), typeof(East.Leaf), typeof(West.Base), typeof(West.Leaf), typeof(Local) })
        {
            Console.Error.WriteLine(string.Join("\t", "Type", type.Module.Name, type.FullName, type.MetadataToken.ToString("X8")));
            foreach (var f in type.GetFields(System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Instance |
                System.Reflection.BindingFlags.DeclaredOnly))
                Console.Error.WriteLine(string.Join("\t", "Field", type.Module.Name, type.FullName, f.Name,
                    f.MetadataToken.ToString("X8"), Convert.ToHexString(f.Module.ResolveSignature(f.MetadataToken))));
        }
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Base), Base);
        Write(nameof(Fields), Fields);
        Write(nameof(Normal), Normal);
        Write(nameof(Framework), Framework);
        Write(nameof(Delegate), Delegate);
        Write(nameof(Forward), Forward);
        Write(nameof(Self), Self);
        Write(nameof(LocalBare), LocalBare);
        Write(nameof(Raise), Raise);
        Write(nameof(Inside), Inside);
        Write(nameof(Bare), Bare);
        Write(nameof(Cascade), Cascade);
        Write(nameof(Nested), Nested);
        Write(nameof(Restore), Restore);
        Write(nameof(Siblings), Siblings);
        Write(nameof(PrivateLeaf), PrivateLeaf);
    }
}
