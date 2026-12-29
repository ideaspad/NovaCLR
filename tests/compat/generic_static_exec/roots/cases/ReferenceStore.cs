using System;

namespace Shared;

public static class Slot<T>
{
    public static T Value;
    public static string Label;
    [ThreadStatic] public static string Local;
    [ThreadStatic] public static T ThreadValue;
    public static T[] Vector;
    public static object Erased;
}

public static class Seed<T>
{
    public static readonly T First;
    public static readonly string Stamp;

    static Seed()
    {
        Home.Runs++;
        First = Slot<T>.Value;
        Stamp = "initializer";
    }
}

public sealed class Link<T>
{
    public static Link<T> Head;
    public Link<T> Next;
    public T Payload;
    public int Count;
}

public sealed class Token
{
    public int Count;
    public Token Next;
}

public static class Home
{
    internal static int Runs;
    private static string saved;
    private static WeakReference watch;

    public static int Unsupported(int x)
    {
        Slot<string>.Value = "forbidden side effect";
        Slot<object>.ThreadValue = new Token { Count = x };
        return x;
    }

    public static int Read(int x)
    {
        GC.Collect();
        string text = Slot<string>.Value;
        if (text == null) return -1;
        return text.Length * 100 + text[0] + (ReferenceEquals(text, Slot<int>.Label) ? 10000 : 0)
            + (ReferenceEquals(text, Slot<string>.Local) ? 20000 : 0);
    }

    public static int Compare(int x)
    {
        string text = Slot<string>.Value;
        return (ReferenceEquals(text, Slot<double>.Label) ? 1 : 0)
            + (text == Slot<double>.Label ? 2 : 0)
            + (ReferenceEquals(text, Seed<string>.First) ? 4 : 0)
            + (ReferenceEquals(Seed<string>.Stamp, "initializer") ? 8 : 0)
            + (ReferenceEquals(text, saved) ? 16 : 0) + 100 * Runs;
    }

    public static int Publish(int x)
    {
        saved = new string((char)x, 7);
        Slot<string>.Value = saved;
        Slot<double>.Label = new string((char)x, 7);
        return Read(0);
    }

    public static int Keep(int x)
    {
        var node = new Token { Count = x };
        node.Next = node;
        watch = new WeakReference(node);
        Slot<int>.Erased = node;
        Slot<object>.Value = node;
        return x;
    }

    public static int Observe(int x)
    {
        GC.Collect();
        return (watch.IsAlive ? 1 : 0) + (Slot<int>.Erased == null ? 0 : 2)
            + (Slot<object>.Value == null ? 0 : 4);
    }

    public static int Clear(int x)
    {
        if (x == 1) Slot<int>.Erased = null;
        else Slot<object>.Value = null;
        return x;
    }

    public static int MakeLink(int x)
    {
        var node = new Link<string>();
        node.Next = node;
        node.Payload = new string('q', x);
        node.Count = x;
        Link<string>.Head = node;
        watch = new WeakReference(node);
        return x;
    }

    public static int InspectLink(int x)
    {
        GC.Collect();
        var root = Link<string>.Head;
        if (root == null) return -1;
        return root.Next.Count + 10 * root.Payload.Length + (watch.IsAlive ? 1 : 0);
    }

    public static int DropLink(int x)
    {
        Link<string>.Head = null;
        return x;
    }

    public static int WatchText(int x)
    {
        string text = new string('p', x);
        watch = new WeakReference(text);
        Slot<int>.Label = text;
        Slot<object>.Value = text;
        Slot<string>.Vector = new string[] { text };
        Link<string>.Head = new Link<string> { Payload = text };
        return ReferenceEquals(watch.Target, text) ? 1 : 0;
    }

    public static int DropText(int x)
    {
        if (x == 1) Slot<int>.Label = null;
        if (x == 2) Slot<object>.Value = null;
        if (x == 3) Slot<string>.Vector = null;
        if (x == 4) Link<string>.Head = null;
        return x;
    }

    public static int CheckText(int x)
    {
        GC.Collect();
        if (!watch.IsAlive) return -1;
        object current = watch.Target;
        return (ReferenceEquals(current, Slot<int>.Label) ? 1 : 0)
            + (ReferenceEquals(current, Slot<object>.Value) ? 2 : 0)
            + (Slot<string>.Vector != null && ReferenceEquals(current, Slot<string>.Vector[0]) ? 4 : 0)
            + (Link<string>.Head != null && ReferenceEquals(current, Link<string>.Head.Payload) ? 8 : 0)
            + (GC.GetGeneration(current) == GC.GetGeneration(watch) ? 16 : 0);
    }

    public static int Unpublish(int x)
    {
        Slot<long>.Label = null;
        return x;
    }

    public static int SetVector(int x)
    {
        var texts = new string[2];
        texts[0] = new string('x', x);
        texts[1] = texts[0];
        Slot<string>.Vector = texts;
        Slot<string[]>.Value = texts;
        return x;
    }

    public static int ReadVector(int x)
    {
        GC.Collect();
        var texts = Slot<string>.Vector;
        if (texts == null) return -1;
        return texts[1].Length + (ReferenceEquals(texts, Slot<string[]>.Value) ? 100 : 0)
            + (ReferenceEquals(texts[0], texts[1]) ? 1000 : 0);
    }
}
