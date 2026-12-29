using System;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Runtime.CompilerServices;
using Table = System.Runtime.CompilerServices.ConditionalWeakTable<object, object>;
internal delegate int Joint32Callback();
internal sealed class Joint32Source {
    internal Joint32Callback Handler;
    internal int Number;
    internal int Read() => Number;
    internal int Run() => Handler();
}
[StructLayout(LayoutKind.Explicit)]
internal struct Joint32Entry {
    [FieldOffset(0)] internal Joint32Source Publisher;
    [FieldOffset(8)] internal Joint32Callback Listener;
    [FieldOffset(16)] internal int Number;
}
public static class Joint32Cases {
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Joint32Source Make(int x) {
        var target = new Joint32Source { Number = x };
        return new Joint32Source { Handler = target.Read };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Box(int x) {
        CONNECTDATA d = default;
        d.pUnk = Make(x);
        return d;
    }

    public static int BoxToPublisher(int x) {
        object o = Box(x);
        GC.Collect();
        var d = (CONNECTDATA)o;
        return ((Joint32Source)d.pUnk).Run();
    }

    public static int WrapperToPublisher(int x) {
        var w = new UnknownWrapper(Make(x));
        GC.Collect();
        return ((Joint32Source)w.WrappedObject).Run();
    }

    public static int ArrayToPublisher(int x) {
        var records = new Joint32Entry[3];
        records[2].Publisher = Make(x);
        records[2].Listener = Make(x + 1).Run;
        records[2].Number = x + 2;
        var copy = records[2];
        records[2] = default;
        GC.Collect();
        return copy.Publisher.Run() ^ copy.Listener() ^ copy.Number;
    }

    public static int Promotion(int x) {
        var source = Make(0);
        GC.Collect();
        source.Handler = Make(x).Run;
        GC.Collect(0);
        return source.Run();
    }

    public static int Threshold(int x) {
        var h = new HandleCollector("test", 0);
        var wrapper = new VariantWrapper(Box(x));
        h.Add();
        h.Add();
        h.Add();
        var d = (CONNECTDATA)wrapper.WrappedObject;
        return ((Joint32Source)d.pUnk).Run();
    }

    public static int DependentToPublisher(int x) {
        var table = new Table();
        object key = new object();
        table.Add(key, Make(x));
        GC.Collect();
        object value;
        return table.TryGetValue(key, out value) ? ((Joint32Source)value).Run() : ~x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Cycle(WeakReference<object> weak, int x) {
        var a = new Joint32Source { Number = x };
        var b = new Joint32Source { Number = ~x };
        a.Handler = b.Read;
        b.Handler = a.Read;
        weak.SetTarget(a);
    }

    public static int UnrootedCycle(int x) {
        var weak = new WeakReference<object>(null);
        Cycle(weak, x);
        GC.Collect();
        object item; return weak.TryGetTarget(out item) ? ~x : x;
    }

    private static int Hold(ref int value) {
        GC.Collect();
        return value;
    }

    public static int InteriorReference(int x) {
        var records = new Joint32Entry[2];
        records[0].Publisher = Make(x);
        records[1].Number = x + 2;
        return Hold(ref records[1].Number) ^ records[0].Publisher.Run();
    }
}
