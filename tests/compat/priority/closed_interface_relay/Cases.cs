extern alias Twin;

using System;
using Channels;
using Branches;
using Endpoints;
using Other = Twin::Channels;

public static class RelayCases
{
    private static IPull<object> Widen(IFeed<string> source) => source;
    private static IPull<int> Keep(IFeed<int> source) => source;
    private static IPush<string> Narrow(IWriter<object> sink) => sink;
    private static IPull<object> Output(IDuplex<object, string> both) => both;

    public static int Covariant(int x)
    {
        object obj = new Pipe<int, string>(x, "value");
        if (obj is not IFeed<string> source) return -101;
        var view = Widen(source);
        GC.Collect();
        return x + ((string)view.Read(x)).Length + (obj == view ? 13 : -13);
    }

    public static int Exact(int x)
    {
        object obj = new Pipe<string, int>("key", x);
        if (obj is IPull<object> || obj is IFeed<object> || obj is IPull<uint>) return -103;
        if (obj is not IFeed<int> source) return -107;
        return Keep(source).Read("marker") ^ 53;
    }

    public static int Contravariant(int x)
    {
        object obj = new Split<int, string>(x, "payload");
        var writer = obj as IWriter<object>;
        if (writer == null) return -109;
        var sink = Narrow(writer);
        return sink.Send("item", ~x, x) + sink.Send(null, 19, 23);
    }

    public static int Multiple(int x)
    {
        object obj = new Split<int, string>(x, "item");
        if (obj is not IDuplex<object, string> both) return -113;
        IPush<string> sink = both;
        var source = Output(both);
        GC.Collect();
        var value = (string)source.Read("marker");
        return sink.Send(value, ~x, x) ^ value.Length;
    }

    public static int Identity(int x)
    {
        object obj = new Pipe<int, string>(x, "first");
        int flags = obj is IPull<object> ? 1 : 0;
        if (obj is IFeed<object>) flags |= 2;
        if (obj is ITag<string>) flags |= 4;
        if (obj is ITag<object>) flags |= 8;
        if (obj is Other.IPull<object>) flags |= 16;
        if (obj is IPull<int>) flags |= 32;
        if (obj is IWriter<string>) flags |= 64;
        return x ^ flags;
    }

    public static int PreferExact(int x)
    {
        object obj = new TwoWriters<int, string>();
        var writer = obj as IWriter<object>;
        if (writer == null) return -127;
        IPush<string> narrow = Narrow(writer);
        IPush<object> wide = writer;
        return narrow.Send("value", ~x, x) - wide.Send("value", 17, 41);
    }

    public static int RejectTwin(int x)
    {
        object obj = new Pipe<string, string>("key", "actual");
        if (obj is not IFeed<string> exact) return -131;
        try
        {
            _ = (Other.IPull<object>)obj;
            return -137;
        }
        catch (InvalidCastException)
        {
            GC.Collect();
            return x - ((string)Widen(exact).Read(x)).Length;
        }
    }

    private static object _saved;

    public static int Save(int x)
    {
        _saved = new Split<string, string>("key", "saved");
        return _saved is IDuplex<string, object> ? x + 11 : -139;
    }

    public static int Restore(int x)
    {
        GC.Collect();
        var both = _saved as IDuplex<object, string>;
        if (both == null) return -149;
        IPush<string> sink = both;
        return sink.Send((string)Output(both).Read(x), ~x, x) - 23;
    }

    public static int Control(int x) => x ^ 71;

    public static void Main()
    {
        foreach (var test in new Func<int, int>[] {
            Covariant, Exact, Contravariant, Multiple, Identity, PreferExact, RejectTwin, Save, Restore, Control
        })
        {
            Console.Write("RelayCases\t" + test.Method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
    }
}
