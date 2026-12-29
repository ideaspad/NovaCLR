using System;
using System.Collections.Generic;

public struct Key : IEquatable<Key>, IComparable<Key>
{
    public int Rank, Group;

    public bool Equals(Key other)
    {
        int before = Group;
        Group = 0;
        return before == other.Group && Rank == other.Rank;
    }

    public int CompareTo(Key other)
    {
        int before = Rank;
        Rank = 0;
        return before < other.Rank ? -7 : before > other.Rank ? 9 : Group - other.Group;
    }

    public override int GetHashCode()
    {
        int before = Rank;
        Rank = 0;
        return unchecked(before * 397 ^ Group);
    }
}

public struct Alternate : IComparable<Alternate>, IEquatable<Alternate>
{
    public int Value;
    public int CompareTo(Alternate other) => 77;
    public bool Equals(Alternate other) => false;
    int IComparable<Alternate>.CompareTo(Alternate other) =>
        Value < other.Value ? 41 : Value > other.Value ? -23 : 0;
    bool IEquatable<Alternate>.Equals(Alternate other) => (Value & 1) == (other.Value & 1);
    public override int GetHashCode() => Value & 1;
}

public struct Label : IEquatable<Label>
{
    public string Text;
    public bool Equals(Label other)
    {
        var before = Text;
        Text = null;
        GC.Collect();
        return before.Length == other.Text.Length;
    }
    public override int GetHashCode() => Text.Length;
}

public struct Guard : IComparable<Guard>
{
    public int Value;
    public int CompareTo(Guard other)
    {
        if (Value == other.Value) throw new InvalidOperationException();
        return Value > other.Value ? 31 : -11;
    }
}

public static class Entry
{
    public static int Equal(int x)
    {
        var a = new Key { Rank = x, Group = 13 };
        var b = new Key { Rank = x / 2, Group = 13 };
        return (EqualityComparer<Key>.Default.Equals(a, b) ? 8 : 4) ^ a.Group;
    }

    public static int Order(int x)
    {
        var a = new Key { Rank = x, Group = 17 };
        var b = new Key { Rank = 0, Group = 15 };
        return Comparer<Key>.Default.Compare(a, b) ^ a.Rank;
    }

    public static int Hash(int x)
    {
        var a = new Key { Rank = x, Group = 23 };
        return EqualityComparer<Key>.Default.GetHashCode(a) ^ a.Rank;
    }

    public static int Explicit(int x)
    {
        var a = new Alternate { Value = x };
        var b = new Alternate { Value = 0 };
        var eq = EqualityComparer<Alternate>.Default;
        var cmp = Comparer<Alternate>.Default;
        GC.Collect();
        return cmp.Compare(a, b) ^ (eq.Equals(a, b) ? 256 : 0) ^ eq.GetHashCode(a);
    }

    public static int Identity(int x) =>
        ReferenceEquals(Comparer<Key>.Default, Comparer<Key>.Default) &&
        ReferenceEquals(EqualityComparer<Alternate>.Default, EqualityComparer<Alternate>.Default) &&
        !ReferenceEquals(EqualityComparer<Key>.Default, EqualityComparer<Alternate>.Default) &&
        !ReferenceEquals(Comparer<Alternate>.Default, Comparer<Key>.Default) ? x : ~x;

    public static int Both(int x)
    {
        var a = new Key { Rank = x, Group = 29 };
        var b = new Alternate { Value = x };
        return EqualityComparer<Key>.Default.GetHashCode(a) ^
               EqualityComparer<Alternate>.Default.GetHashCode(b) ^ a.Rank;
    }

    public static int References(int x)
    {
        var a = new Label { Text = new string('k', x == 0 ? 1 : 3) };
        var b = new Label { Text = new string('l', 3) };
        var eq = EqualityComparer<Label>.Default;
        return (eq.Equals(a, b) ? 32 : 0) ^ eq.GetHashCode(a);
    }

    public static int Caught(int x)
    {
        var a = new Guard { Value = x };
        var b = new Guard { Value = 0 };
        var cmp = Comparer<Guard>.Default;
        try { return cmp.Compare(a, b); }
        catch (InvalidOperationException) { return 127; }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Equal, Order, Hash, Explicit, Identity, Both, References, Caught })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
