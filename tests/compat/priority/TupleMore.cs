#nullable disable
using System;
using System.Runtime.CompilerServices;

internal struct MorePair
{
    public int A;
    public int B;

    public bool Same(object other) => base.Equals(other);
    public int StableHash() => base.GetHashCode();
    public string Name() => base.ToString();
}

public static class TupleMoreCases
{
    public static int StructBase(int x)
    {
        var left = new MorePair { A = x, B = ~x };
        var right = left;
        if (!left.Same(right) || left.Same(null) || left.Same(x)) return 1;
        if (left.StableHash() != right.StableHash() || left.Name() != "MorePair") return 2;
        right.B = x;
        return left.Same(right) ? 3 : ~x;
    }

    public static int InterfaceValue(int x)
    {
        var value = (x, 2, 3, 4, 5, 6, 7, 8, ~x);
        ITuple items = value;
        value.Item1 = ~x;
        return unchecked(items.Length + (int)items[0] * 17 + (int)items[8] * 23);
    }

    public static int InterfaceTuple(int x)
    {
        ITuple items = Tuple.Create(x, 2, 3, 4, 5, 6, 7, ~x);
        int sum = 0;
        for (int i = 0; i < items.Length; ++i) sum = unchecked(sum * 17 + (int)items[i]);
        return sum;
    }

    public static int InterfaceRange(int x)
    {
        ITuple items = Tuple.Create(x, ~x);
        try { return (int)items[x]; }
        catch (IndexOutOfRangeException) { return 37; }
    }

    public static int InterfaceEmpty(int x)
    {
        ITuple items = ValueTuple.Create();
        try { return (int)items[x]; }
        catch (IndexOutOfRangeException) { return items.Length ^ 7; }
    }

    public static int InterfaceNull(int x)
    {
        ITuple items = x < 0 ? null : Tuple.Create(x);
        try { return items.Length; }
        catch (NullReferenceException) { return 19; }
    }

    public static int Empty(int x)
    {
        ValueTuple value = default;
        return value.Equals((object)value) && !value.Equals(null) && value.ToString() == "()"
            ? value.GetHashCode() ^ x : 41;
    }

    private static int Text(string text)
    {
        int digest = 0;
        for (int i = 0; i < text.Length; ++i) digest = unchecked(digest * 31 + text[i]);
        return digest;
    }

    public static int Overrides1(int x)
    {
        var tuple = Tuple.Create(x);
        var same = Tuple.Create(x);
        var other = Tuple.Create(x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides2(int x)
    {
        var tuple = Tuple.Create(x, ~x);
        var same = Tuple.Create(x, ~x);
        var other = Tuple.Create(x, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides3(int x)
    {
        var tuple = Tuple.Create(x, ~x, x ^ 3);
        var same = Tuple.Create(x, ~x, x ^ 3);
        var other = Tuple.Create(x, ~x, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x, x ^ 3);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides4(int x)
    {
        var tuple = Tuple.Create(x, ~x, x ^ 3, x ^ 7);
        var same = Tuple.Create(x, ~x, x ^ 3, x ^ 7);
        var other = Tuple.Create(x, ~x, x ^ 3, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x, x ^ 3, x ^ 7);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides5(int x)
    {
        var tuple = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13);
        var same = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13);
        var other = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides6(int x)
    {
        var tuple = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17);
        var same = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17);
        var other = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides7(int x)
    {
        var tuple = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19);
        var same = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19);
        var other = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }

    public static int Overrides8(int x)
    {
        var tuple = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19, x ^ 23);
        var same = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19, x ^ 23);
        var other = Tuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19, x ^ 41);
        if (!tuple.Equals(same) || tuple.Equals(other) || tuple.Equals(null)) return 1;
        var value = ValueTuple.Create(x, ~x, x ^ 3, x ^ 7, x ^ 13, x ^ 17, x ^ 19, x ^ 23);
        var equal = same.ToValueTuple();
        if (!value.Equals((object)equal) || value.Equals((object)other.ToValueTuple()) || value.Equals(null)) return 2;
        if (value.GetHashCode() != equal.GetHashCode() || tuple.GetHashCode() != same.GetHashCode()) return 3;
        if (value.ToString() != tuple.ToString()) return 4;
        return unchecked(Text(tuple.ToString()) * 37 + tuple.GetHashCode());
    }
}
