extern alias Twin;

using System;
using Models;

sealed class Leaf : Branch
{
    public new sbyte Code;
    public new int Value;
    public new object? Link;
    public Root? Owner;

    public Leaf(int input) : base(input, 5)
    {
        Value = input + 2;
        Code = (sbyte)(input - 128);
    }
}

public static class FieldClient
{
    public static int Chain(int x)
    {
        var item = new Leaf(x);
        Branch branch = item;
        Root root = item;
        int bits = root.Seed == x + 5 && root.Value == x + 6 ? 1 : 0;
        if (branch.Value == x - 5 && item.Value == x + 2) bits |= 2;
        if (item.Code == (sbyte)(x - 128) && branch.Code == (byte)(x + 255) &&
            root.Code == (short)(x + 32772)) bits |= 4;
        if (root.Flag == (x + 5 < 0) && root.Wide == (((long)(x + 5) << 32) | 37L)) bits |= 8;
        return x ^ bits;
    }

    public static int External(int x)
    {
        var b = new Branch(x);
        Root root = b;
        int bits = b.Sum() == x - 7 + (x + 8) + (byte)(x + 255) ? 1 : 0;
        root.Write(x);
        if (root.Read() == ((x + 7) ^ (x + 3) ^ (short)x)) bits |= 2;
        root.Code = (short)(x + 123);
        b.Code = (byte)(x + 4);
        if (root.Read() == ((x + 7) ^ (x + 3) ^ (short)(x + 123))) bits |= 4;
        if (b.Sum() == x - 7 + (x + 3) + (byte)(x + 4) && root.Flag == (x + 7 >= 0)) bits |= 8;
        return x ^ bits;
    }

    public static int Hidden(int x)
    {
        var item = new Leaf(x);
        Branch branch = item;
        Root root = item;
        root.Value = x + 9;
        branch.Value = x + 11;
        item.Value = x + 8;
        int bits = root.Value == x + 9 && branch.Value == x + 11 && item.Value == x + 8 ? 1 : 0;
        root.Link = item;
        branch.Link = new Leaf(~x);
        item.Link = new Leaf(0);
        GC.Collect();
        if (root.Link == item) bits |= 2;
        if (branch.Link != item && branch.Link != item.Link) bits |= 4;
        if (item.Link != null && branch.Link != null) bits |= 8;
        return x ^ bits;
    }

    public static int Alias(int x)
    {
        var other = new Twin::Models.Root(x);
        var current = new Root(x);
        int bits = other.Seed == x - 13 && current.Seed == x ? 1 : 0;
        if (other.Value == x + 99 && current.Value == x + 1) bits |= 2;
        other.Value = x + 5;
        current.Value = x + 8;
        if (other.Read() == (x - 13) - (x + 5)) bits |= 4;
        if (current.Read() == (x ^ (x + 8) ^ (short)(x + 32767))) bits |= 8;
        return x ^ bits;
    }

    private static void Update(ref int a, ref int b, ref long c)
    {
        GC.Collect();
        a += 17;
        b -= 3;
        c ^= 0x4000_0000_0000_0011L;
    }

    public static int Interior(int x)
    {
        var item = new Leaf(x);
        Branch branch = item;
        Root root = item;
        Update(ref root.Value, ref branch.Value, ref root.Wide);
        int bits = root.Value == x + 23 && branch.Value == x - 8 ? 1 : 0;
        if (item.Value == x + 2 && root.Wide == ((((long)(x + 5) << 32) | 37L) ^ 0x4000_0000_0000_0011L)) bits |= 2;
        if (root.Price == (x + 5) + 0.25 && root.Delta == (float)((x + 5) - 0.5)) bits |= 4;
        root.Price = x + 1.25;
        root.Delta = (float)(x + 1.5);
        if (root.Price == x + 1.25 && root.Delta == (float)(x + 1.5)) bits |= 8;
        return x ^ bits;
    }

    private static Root? saved;

    public static int Store(int x)
    {
        Root root = new Leaf(x);
        root.Link = new Branch(~x);
        saved = root;
        return ReferenceEquals(saved, root) ? x ^ 15 : x;
    }

    public static int Recall(int x)
    {
        GC.Collect();
        Root root = saved!;
        int bits = root.Value == root.Seed + 1 ? 1 : 0;
        if (root.Link != null && root.Link != root) bits |= 2;
        if (root.Code == (short)(root.Seed + 32767)) bits |= 4;
        if (root.Read() == (root.Seed ^ root.Value ^ root.Code)) bits |= 8;
        return x ^ bits;
    }

    public static int CollectBefore(int x)
    {
        GC.Collect();
        return x ^ 15;
    }

    public static int CollectAfter(int x)
    {
        GC.Collect();
        return x ^ 15;
    }

    public static int Recovery(int x)
    {
        int bits = 0;
        Root? value = null;
        try { value!.Value = x; }
        catch (NullReferenceException) { bits |= 1; }
        try { bits ^= value!.Value; }
        catch (NullReferenceException) { bits |= 2; }
        try { bits ^= value!.Read(); }
        catch (NullReferenceException) { bits |= 4; }
        value = new Root(x);
        try { bits ^= value.Divide(0); }
        catch (DivideByZeroException) { bits |= 8; }
        return value.Value == x + 1 ? x ^ bits : x;
    }

    public static int UnnamedBase(int x)
    {
        var item = new Twin::Models.Descendant(x);
        int bits = item.Value == x + 11 ? 1 : 0;
        if (item.Sum() == x - 8 + (x + 11)) bits |= 2;
        item.Value = ~x;
        GC.Collect();
        if (item.Value == ~x) bits |= 4;
        if (item.Sum() == x - 8 + ~x) bits |= 8;
        return x ^ bits;
    }

    private static void Flip(ref bool value)
    {
        GC.Collect();
        value = !value;
    }

    public static int BooleanAddress(int x)
    {
        Root item = new Branch(x);
        bool original = item.Flag;
        Flip(ref item.Flag);
        int bits = item.Flag != original ? 1 : 0;
        if (item.Value == x + 8) bits |= 2;
        Flip(ref item.Flag);
        if (item.Flag == original) bits |= 4;
        if (item.Code == (short)(x + 7 + 32767)) bits |= 8;
        return x ^ bits;
    }

    private static object KeepObject(object value) => value;

    public static int Casts(int x)
    {
        var leaf = new Leaf(x);
        leaf.Owner = new Branch(x);
        object value = KeepObject(leaf);
        object other = KeepObject(new Twin::Models.Root(~x));
        int bits = value is Root && value is Branch ? 1 : 0;
        if (other is Twin::Models.Root && other is not Root && value is not Twin::Models.Root) bits |= 2;
        if (((Root)value).Seed == x + 5 && ((Root)KeepObject(leaf.Owner)).Seed == x + 7) bits |= 4;
        try { bits ^= ((Root)other).Value; }
        catch (InvalidCastException) { bits |= 8; }
        return x ^ bits;
    }

    private static void Write(string name, Func<int, int> method)
    {
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("FieldClient\t" + name + "\t" +
            string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(CollectBefore), CollectBefore);
        Write(nameof(Chain), Chain);
        Write(nameof(External), External);
        Write(nameof(Hidden), Hidden);
        Write(nameof(Alias), Alias);
        Write(nameof(Interior), Interior);
        Write(nameof(Store), Store);
        Write(nameof(CollectAfter), CollectAfter);
        Write(nameof(Recall), Recall);
        Write(nameof(Recovery), Recovery);
        Write(nameof(Casts), Casts);
        Write(nameof(UnnamedBase), UnnamedBase);
        Write(nameof(BooleanAddress), BooleanAddress);
    }
}
