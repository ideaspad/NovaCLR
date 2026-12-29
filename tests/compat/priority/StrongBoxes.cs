#nullable disable
using System;
using System.Runtime.CompilerServices;

public static class StrongBoxCases
{
    public static int Constructors(int x)
    {
        var first = new StrongBox<int>();
        var other = new StrongBox<int>(x);
        if (first.Value != 0 || other.Value != x) return 1;
        first.Value = ~other.Value;
        return first.Value ^ (other.Value & 7);
    }

    public static int Alias(int x)
    {
        var box = new StrongBox<int>(x);
        IStrongBox alias = box;
        alias.Value = x ^ 31;
        if (box.Value != (x ^ 31)) return 1;
        box.Value = unchecked(x + 37);
        return (int)alias.Value;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static IStrongBox Make(int x) => new StrongBox<int>(x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Touch(ref int value)
    {
        GC.Collect();
        value ^= 59;
        return value;
    }

    public static int AddressOwner(int x) => Touch(ref new StrongBox<int>(x).Value);

    public static int AddressAlias(int x)
    {
        var box = new StrongBox<int>(x);
        IStrongBox alias = box;
        int changed = Touch(ref box.Value);
        if ((int)alias.Value != changed) return 1;
        alias.Value = x ^ 137;
        return Touch(ref box.Value);
    }

    public static int ValueCopy(int x)
    {
        IStrongBox box = Make(x);
        object a = box.Value;
        object b = box.Value;
        if (object.ReferenceEquals(a, b) || !a.Equals(b)) return 1;
        box.Value = ~x;
        GC.Collect();
        if ((int)a != x || (int)b != x) return 2;
        return (int)box.Value;
    }

    public static int WrongType(int x)
    {
        IStrongBox box = new StrongBox<int>(x);
        int flags = 0;
        try { box.Value = "text"; }
        catch (InvalidCastException) { flags |= 1; }
        try { box.Value = (short)x; }
        catch (InvalidCastException) { flags |= 2; }
        try { box.Value = null; }
        catch (NullReferenceException) { flags |= 4; }
        return (int)box.Value ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Nulls(StrongBox<int> concrete, IStrongBox alias, int x)
    {
        int flags = 0;
        try { concrete.Value = x; }
        catch (NullReferenceException) { flags |= 1; }
        try { x ^= concrete.Value; }
        catch (NullReferenceException) { flags |= 2; }
        try { alias.Value = x; }
        catch (NullReferenceException) { flags |= 4; }
        try { x ^= (int)alias.Value; }
        catch (NullReferenceException) { flags |= 8; }
        return x ^ flags;
    }

    public static int NullReceivers(int x) => Nulls(null, null, x);
}
