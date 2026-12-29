extern alias Twin;

using System;
using Store;
using Branches;
using Other = Twin::Store;

public sealed class LocalFilter : IFilter<Parent, Child>
{
    private readonly Child _value = new Child();
    public Child Read() => _value;
    public int Count(int x) => x - 59;
    public int Accept(Parent value) => value == _value ? 61 : -61;
}

public static class BranchTests
{
    private static ISource<object> Up(IFeed<string> source) => source;
    private static ISink<string> Down(IWriter<object> sink) => sink;
    private static ISource<object> Left(IFilter<object, string> source) => source;
    private static ISink<string> Right(IFilter<object, string> sink) => sink;
    private static ISource<int> Exact(IFeed<int> source) => source;
    private static IBox<string> Fixed(IEnvelope<string> source) => source;
    private static int Forward(ISource<Parent> source, ISink<Child> sink, int x)
    {
        Parent value = source.Read();
        GC.Collect();
        return source.Count(x) - sink.Accept((Child)value);
    }

    private static int Relay(IFilter<Parent, Child> source, int x) => Forward(source, source, x);

    public static int NamedArguments(int x)
    {
        object obj = new LocalFilter();
        var both = obj as IFilter<Parent, Child>;
        if (both == null || obj is ISource<Other.Parent> || obj is ISink<Other.Child>) return -137;
        return Relay(both, x);
    }

    public static int Covariant(int x)
    {
        object obj = new TextFilter();
        var source = obj as IFeed<string>;
        if (source == null) return -101;
        var view = Up(source);
        GC.Collect();
        return view.Count(x) + ((string)view.Read()).Length + (view == obj ? 1 : 0);
    }

    public static int Contravariant(int x)
    {
        object obj = new TextFilter();
        var sink = obj as IWriter<object>;
        if (sink == null) return -103;
        var view = Down(sink);
        return x ^ (view.Accept("written") - view.Accept(null) + (view == obj ? 16 : 0));
    }

    public static int WrongAssembly(int x)
    {
        object obj = new TextFilter();
        if (obj is not IFeed<string> source) return -139;
        try
        {
            _ = (Other.ISource<object>)source;
            return -149;
        }
        catch (InvalidCastException)
        {
            return Up(source).Count(x);
        }
    }

    public static int Diamond(int x)
    {
        object obj = new TextFilter();
        if (obj is not IFilter<object, string> filter) return -107;
        ISource<object> source = Left(filter);
        ISink<string> sink = Right(filter);
        return source.Count(x) ^ sink.Accept((string)source.Read());
    }

    public static int NumericExact(int x)
    {
        object obj = new Numeric();
        int flags = obj is ISource<object> ? 1 : 0;
        if (obj is IFeed<object>) flags |= 2;
        if (obj is ISource<uint>) flags |= 4;
        if (obj is not IFeed<int> feed) return -109;
        var view = Exact(feed);
        return view.Count(x) + view.Read() + flags;
    }

    public static int InvariantExact(int x)
    {
        object obj = new Parcel();
        if (obj is IBox<object> || obj is IEnvelope<object>) return -113;
        var box = obj as IEnvelope<string>;
        return box == null ? -127 : Fixed(box).Cost(x);
    }

    public static int Identity(int x)
    {
        object obj = new TextFilter();
        int flags = obj is ISource<object> ? 1 : 0;
        if (obj is ISink<string>) flags |= 2;
        if (obj is IFilter<string, object>) flags |= 4;
        if (obj is Other.ISource<object> || obj is Other.ISink<string>) flags |= 8;
        if (obj is ISource<Child>) flags |= 16;
        if (obj is IFilter<Child, Parent>) flags |= 32;
        if (obj is IFilter<Child, object>) flags |= 64;
        return x ^ flags;
    }

    public static void Main()
    {
        foreach (var test in new Func<int, int>[] {
            Covariant, Contravariant, Diamond, NumericExact, InvariantExact, Identity, NamedArguments,
            WrongAssembly
        })
        {
            Console.Write("BranchTests\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
