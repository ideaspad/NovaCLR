using System.Runtime.CompilerServices;

public interface ICounter
{
    void Add(int delta);
    int Read();

    int Step(int delta)
    {
        Add(delta);
        Add(3);
        return Read();
    }
}

public struct Counter : ICounter
{
    public int Value;
    public Counter(int x) => Value = x;
    public void Add(int delta) => Value = unchecked(Value + delta);
    public int Read() => Value;
}

public sealed class Reference : ICounter
{
    public int Value;
    public Reference(int x) => Value = x;
    public void Add(int delta) => Value = unchecked(Value - delta);
    public int Read() => Value;
}

public struct Other
{
    public int Value;
}

public static class InterfaceCast
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Unpack(object source)
    {
        ICounter item = (ICounter)source;
        return item == null ? -9 : item.Step(7);
    }
}

public static class ClassCast
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Unpack(object source)
    {
        Reference item = (Reference)source;
        return item == null ? -7 : item.Value;
    }
}

public static class ValueCast
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Unpack(object source) => ((Counter)source).Value;
}

public static class StructCases
{
    public static int Direct(int x)
    {
        ICounter item = new Counter(x);
        item.Add(5);
        return item.Read();
    }

    public static int Shared(int x)
    {
        Counter original = new Counter(x);
        ICounter first = original;
        ICounter alias = first;
        int changed = first.Step(7);
        alias.Add(5);
        return unchecked(changed + 3 * first.Read() + 7 * alias.Read() + 11 * original.Value);
    }

    public static int Original(int x)
    {
        Counter original = new Counter(x);
        ICounter item = original;
        item.Step(7);
        return original.Value;
    }

    public static int Copy(int x)
    {
        ICounter item = new Counter(x);
        item.Step(7);
        Counter copy = (Counter)item;
        copy.Add(11);
        return unchecked(copy.Value + 3 * item.Read());
    }

    public static int Independent(int x)
    {
        Counter original = new Counter(x);
        ICounter first = original;
        ICounter second = original;
        first.Step(7);
        return unchecked(first.Read() + 3 * second.Read());
    }

    public static int ClassDefault(int x)
    {
        ICounter item = new Reference(x);
        return item.Step(7);
    }

    public static int RoundTrip(int x)
    {
        object boxed = new Counter(x);
        int changed = InterfaceCast.Unpack(boxed);
        return unchecked(changed + 5 * ValueCast.Unpack(boxed));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Mask(object source) =>
        (source is ICounter ? 1 : 0) + (source is Reference ? 2 : 0) + (source is Counter ? 4 : 0);

    public static int MatchStruct(int x) => Mask(new Counter(x));
    public static int MatchClass(int x) => Mask(new Reference(x));
    public static int MatchOther(int x) => x == 0 ? Mask(null) : Mask(new Other { Value = x });

    public static int CastInterface(int x)
    {
        if (x < 0) return InterfaceCast.Unpack(new Other { Value = x });
        if (x == 0) return InterfaceCast.Unpack(null);
        if (x == 1) return InterfaceCast.Unpack(new Reference(x));
        return InterfaceCast.Unpack(new Counter(x));
    }

    public static int CastClass(int x)
    {
        if (x < 0) return ClassCast.Unpack(new Counter(x));
        if (x == 0) return ClassCast.Unpack(null);
        return ClassCast.Unpack(new Reference(x));
    }

    public static int Unbox(int x)
    {
        if (x == -1) return ValueCast.Unpack(new Reference(x));
        if (x == 0) return ValueCast.Unpack(null);
        return ValueCast.Unpack(new Counter(x));
    }
}
