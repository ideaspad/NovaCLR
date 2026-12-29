extern alias Twin;

using System;
using System.Reflection;
using Bridge;
using Wire;
using Other = Twin::Wire;

sealed class Local : ISource<string>, ISink<object>
{
    private readonly int _seed;
    public Local(int x) => _seed = x + 23;
    public string Read() => "local";
    public int Sample(int x) => x - _seed * 3;
    public int Submit(object value) => value == null ? 97 : _seed ^ 87;
}

sealed class LocalStep : TextSource
{
    public LocalStep(int x) : base("step", x + 2) { }
    public override int Step(int x) => base.Step(x) ^ 103;
}

sealed class LocalPeer : Peer
{
    public LocalPeer() : base("peer") { }
    public override int Step(int x) => x + 239;
}

sealed class LocalOverride : TextSource
{
    public LocalOverride(int x) : base("override", x) { }
    public override int Sample(int x) => base.Sample(x) * 13;
}

sealed class Hidden : TextSource
{
    public Hidden(int x) : base("hidden", x) { }
    public new int Sample(int x) => x - 191;
}

public static class VarianceApp
{
    public static int Exact(int x)
    {
        ISource<string> source = new TextSource("exact", x);
        return source.Sample(x + 1) + source.Read().Length;
    }

    public static int Widen(int x)
    {
        ISource<object> source = new TextSource("wide", x);
        string text = (string)source.Read();
        return source.Sample(x - 5) + text.Length;
    }

    public static int Narrow(int x)
    {
        ISink<string> sink = new GeneralSink(x);
        return sink.Submit("item") * 7 - sink.Submit(null!);
    }

    public static int Both(int x)
    {
        IConversion<string, object> view = new TextConversion("converted");
        string result = (string)view.Convert("input");
        return result.Length + (view.Convert(null!) == null ? x : -x);
    }

    public static int PreferExact(int x)
    {
        var target = new MultipleSink(x);
        ISink<string> text = target;
        ISink<object> any = target;
        return text.Submit("text") * 7 - any.Submit("object");
    }

    public static int LocalBody(int x)
    {
        var target = new Local(x);
        ISource<object> source = target;
        ISink<string> sink = target;
        return source.Sample(x) - sink.Submit((string)source.Read());
    }

    private static int Pass(ISource<object> source, ISink<string> sink, int x) =>
        source.Sample(x) + sink.Submit((string)source.Read());

    public static int AcrossFrame(int x)
    {
        ISource<string> source = new TextSource("frame", x);
        ISink<object> sink = new GeneralSink(x - 5);
        return Pass(source, sink, x + 1);
    }

    public static int Reenter(int x)
    {
        ISource<object> source = new LocalStep(x);
        return source.Sample(x - 3);
    }

    public static int Override(int x)
    {
        ISource<object> source = new LocalOverride(x);
        return source.Sample(x + 3);
    }

    public static int NewSlot(int x)
    {
        var ob = new Hidden(x);
        ISource<object> source = ob;
        return source.Sample(x + 7) - ob.Sample(x);
    }

    public static int Third(int x)
    {
        var p = new Peer("remote");
        ISource<object> source = p;
        ISink<string> sink = p;
        return Pass(source, sink, x);
    }

    public static int ThirdCallback(int x)
    {
        ISource<object> source = new LocalPeer();
        var function = new Func<int, int>(source.Sample);
        return function(x) * 11 - source.Sample(x - 1);
    }

    public static int TwoClosures(int x)
    {
        ISource<string> exact = new TextSource("dual", x);
        ISource<object> wider = exact;
        object value = wider.Read();
        return exact.Read().Length * exact.Sample(x) - wider.Sample(x + 1) + ((string)value).Length;
    }

    public static int ExplicitClosures(int x)
    {
        var source = new ExplicitSource("closed", x);
        ISource<string> exact = source;
        ISource<object> other = source;
        return exact.Read().Length + exact.Sample(x) * 5 - other.Sample(x + 3) +
            (other.Read() == null ? 17 : 0);
    }

    public static int ExplicitDelegate(int x)
    {
        var source = new ExplicitSource("delegate", x);
        ISource<string> first = source;
        ISource<object> second = source;
        var a = new Func<int, int>(first.Sample);
        var b = new Func<int, int>(second.Sample);
        return a(x) - b(x + 1) + (a.Method != b.Method ? 89 : -89);
    }

    public static int WrongOutput(int x)
    {
        object value = new ObjectSource();
        int bits = value is ISource<string> ? 1 : 2;
        try { return ((ISource<string>)value).Sample(x); }
        catch (InvalidCastException) { return ((ISource<object>)value).Sample(x) + bits; }
    }

    public static int WrongInput(int x)
    {
        object value = new TextSink();
        int bits = value is ISink<object> ? 4 : 8;
        try { return ((ISink<object>)value).Submit(new Local(x)); }
        catch (InvalidCastException) { return ((ISink<string>)value).Submit("ok") + x - bits; }
    }

    public static int WrongClassArgument(int x)
    {
        object value = new ChildMeasure();
        int bits = value is IMeasure<Other.Parent> ? 8 : 2;
        bits |= value is IMeasure<Parent> ? 16 : 4;
        return ((IMeasure<Parent>)value).Measure(x) + bits;
    }

    public static int WrongClassDirection(int x)
    {
        object value = new ParentMeasure();
        int bits = value is IMeasure<Child> ? 1 : 2;
        return ((IMeasure<Parent>)value).Measure(x) + bits;
    }

    public static int ClassInput(int x)
    {
        ISink<Child> sink = new AnimalSink();
        return sink.Submit(new Child(x));
    }

    public static int ClassOutput(int x)
    {
        IConversion<Child, Parent> echo = new AnimalEcho();
        var child = new Child(x + 41);
        Parent result = echo.Convert(child);
        GC.Collect();
        return result.Weight - (result == child ? 1 : 17);
    }

    public static int ClassArgument(int x)
    {
        IMeasure<Parent> source = new ChildMeasure();
        return source.Measure(x + 3);
    }

    public static int Number(int x)
    {
        IMeasure<int> exact = new NumberSource();
        object target = exact;
        int flags = target is IMeasure<object> ? 8 : 1;
        return exact.Measure(x) + flags;
    }

    public static int Invariant(int x)
    {
        IFixed<string> exact = new TextFixed();
        object target = exact;
        int flags = target is IFixed<object> ? 16 : 3;
        return exact.Value(x) + flags;
    }

    public static int WrongWay(int x)
    {
        object receiver = new GeneralSink(x);
        int flags = receiver is ISink<string> ? 1 : 0;
        receiver = new TextSource("object", x);
        flags |= receiver is ISource<object> ? 2 : 0;
        flags |= receiver is ISink<string> ? 4 : 0;
        return ((ISource<object>)receiver).Sample(x) + flags;
    }

    public static int Alias(int x)
    {
        ISource<object> a = new TextSource("base", x);
        Other.ISource<object> b = new Other.TextSource("twin", x);
        return a.Sample(x) * 7 - b.Sample(x);
    }

    public static int WrongImage(int x)
    {
        object target = new Other.TextSource("second", x);
        if (target is ISource<object>) return -1;
        try { return ((ISource<object>)target).Sample(x); }
        catch (InvalidCastException) { return ((Other.ISource<object>)target).Sample(x); }
    }

    private static object? _primed;

    public static int Prime(int x)
    {
        var instance = new Local(x);
        _primed = instance;
        return instance.Sample(x);
    }

    public static int ReadPrime(int x)
    {
        GC.Collect();
        ISource<object> source = (ISource<object>)_primed!;
        return source.Sample(x) - ((string)source.Read()).Length;
    }

    public static int TwinOnly(int x)
    {
        Other.ISource<object> source = new Other.TextSource("twin-only", x);
        return source.Sample(x + 3);
    }

    private static Func<int, int>? _saved;

    public static int Save(int x)
    {
        ISource<object> source = new LocalStep(x);
        _saved = new Func<int, int>(source.Sample);
        return _saved(x);
    }

    public static int Restore(int x)
    {
        GC.Collect();
        return _saved!(x + 5);
    }

    public static int SaveThird(int x)
    {
        ISource<object> source = new LocalPeer();
        _saved = new Func<int, int>(source.Sample);
        return _saved(x);
    }

    public static int RestoreThird(int x) => Restore(x - 11);

    public static int SaveExplicit(int x)
    {
        ISource<object> source = new ExplicitSource("retained", x);
        _saved = new Func<int, int>(source.Sample);
        return _saved(x);
    }

    public static int RestoreExplicit(int x) => Restore(x + 17);

    public static int SaveOverride(int x)
    {
        ISource<object> source = new LocalOverride(x);
        _saved = new Func<int, int>(source.Sample);
        return _saved(x);
    }

    public static int RestoreOverride(int x) => Restore(x + 1);

    public static int UnnamedResult(int x)
    {
        ISource<object> source = new ProjectedSource();
        return source.Sample(x) + (source.Read() == null ? 479 : 487);
    }

    public static int VariantOrder(int x)
    {
        ISink<Child> general = new FirstGeneral();
        ISink<Child> parent = new FirstParent();
        var value = new Child(x);
        return general.Submit(value) * 7 - parent.Submit(value);
    }

    public static int ExactLater(int x)
    {
        ISink<Parent> view = new FirstGeneral();
        return view.Submit(new Child(x - 3)) + 491;
    }

    public static int NullRecovery(int x)
    {
        ISource<object>? source = x == 151 ? new Local(x) : null;
        try { return source!.Sample(x); }
        catch (NullReferenceException)
        {
            source = new TextSource("after", x);
            return source.Sample(x + 19);
        }
    }

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        if (args.Length > 0)
        {
            Sites.Show();
            return;
        }
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(VarianceApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            var f = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine("VarianceApp\t" + method.Name + "\t" +
                string.Join("\t", Array.ConvertAll(values, f.Invoke)));
        }
    }
}
