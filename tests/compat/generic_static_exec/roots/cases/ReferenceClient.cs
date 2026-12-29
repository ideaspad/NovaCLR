using System;
using Shared;

public static class Guest
{
    private static string remembered;
    private static WeakReference watch;

    public static int PublishWeak(int x)
    {
        string text = new string('r', x);
        watch = new WeakReference(text);
        Slot<long>.Label = text;
        return ReferenceEquals(watch.Target, Slot<long>.Label) ? 1 : 0;
    }

    public static int PublishLocal(int x)
    {
        string text = new string('s', x);
        watch = new WeakReference(text);
        Slot<int>.Local = text;
        return ReferenceEquals(watch.Target, Slot<int>.Local) ? 1 : 0;
    }

    public static int ReadLocal(int x)
    {
        string text = Slot<int>.Local;
        return text == null ? -1 : text.Length;
    }

    public static int ReadFirst(int x) => Seed<string>.First == null ? 0 : 1;

    public static int StoreText(int x)
    {
        Slot<string>.Value = null;
        return x;
    }

    public static int CheckWeak(int x)
    {
        GC.Collect();
        return watch.IsAlive ? 1 : 0;
    }

    public static int Begin(int x)
    {
        string first = new string((char)x, 5);
        remembered = first;
        Slot<string>.Value = first;
        Slot<int>.Label = first;
        Slot<double>.Label = new string((char)x, 5);
        Slot<string>.Local = first;
        return Inspect(x);
    }

    public static int Inspect(int x)
    {
        GC.Collect();
        string text = Slot<string>.Value;
        if (text == null) return -1;
        return text.Length * 100 + text[0] + (ReferenceEquals(text, remembered) ? 10000 : 0)
            + (ReferenceEquals(text, Slot<int>.Label) ? 20000 : 0)
            + (ReferenceEquals(text, Slot<double>.Label) ? 40000 : 0)
            + (ReferenceEquals(text, Slot<string>.Local) ? 80000 : 0);
    }

    public static int Init(int x)
        => (ReferenceEquals(Seed<string>.First, remembered) ? 1 : 0)
            + (ReferenceEquals(Seed<string>.Stamp, "initializer") ? 10 : 0);

    public static int Copy(int x)
    {
        ref string target = ref (x == 0 ? ref Slot<string>.Value : ref Slot<double>.Label);
        GC.Collect();
        target = Slot<int>.Label;
        return ReferenceEquals(target, remembered) ? 1 : 0;
    }

    public static int Reset(int x)
    {
        Slot<string>.Value = null;
        Slot<int>.Label = null;
        Slot<string>.Local = null;
        Slot<double>.Label = null;
        return Inspect(0);
    }
}
