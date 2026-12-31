using System;
using System.Runtime.CompilerServices;

namespace UserArrays;

public static class Cases
{
    private struct Slot { public Array Value; }
    private sealed class Item { public int Tag; }
    private struct Pair { public Item A, B; }
    private struct Cell { public int Number; public Pair Links; }
    private static Array Forward(Array value) => value;
    private static T[] Recover<T>(Array value) => Unsafe.As<T[]>(value);

    public static int Field()
    {
        var slots = new Slot[3];
        var items = new int[4];
        slots[2].Value = items;
        int[] alias = Unsafe.As<int[]>(slots[2].Value);
        slots[2].Value = null;
        alias[1] = 53;
        return items[1] + alias.Length;
    }

    public static int Returned()
    {
        var data = new short[7];
        short[] alias = Unsafe.As<short[]>(Forward(data));
        alias[2] = -37;
        return alias == data ? data[2] : -1;
    }

    public static int Generic()
    {
        var data = new long[3];
        Recover<long>(data)[2] = 91;
        return (int)data[2];
    }

    public static int Erased()
    {
        object data = new byte[9];
        return Unsafe.As<byte[]>(data).Length;
    }

    public static int Null() => Unsafe.As<int[]>(null) == null ? 42 : -1;
    public static int Empty() => Recover<ushort>(Forward(new ushort[0])).Length;

    public static int References()
    {
        var data = new Item[3];
        data[1] = new Item { Tag = 19 };
        var alias = Recover<Item>(data);
        data = null;
        GC.Collect();
        return alias[1].Tag;
    }

    public static int Nested()
    {
        var data = new Cell[2];
        data[1].Number = 21;
        data[1].Links.A = new Item { Tag = 34 };
        data[1].Links.B = new Item { Tag = 55 };
        var alias = Recover<Cell>(Forward(data));
        data = null;
        GC.Collect();
        return alias[1].Links.A.Tag + alias[1].Links.B.Tag + alias[1].Number;
    }

    public static int Signedness() => Unsafe.As<uint[]>(new int[2]).Length;
    public static int HideRoots() => Unsafe.As<long[]>(new object[2]).Length;
    public static int InventRoots() => Unsafe.As<object[]>(new long[2]).Length;
    public static int Covariance() => Unsafe.As<object[]>(new string[2]).Length;
    public static int Scalar() => Unsafe.As<string>(new object()).Length;
    private static int writes;
    public static int WrongAtRuntime()
    {
        writes++;
        return Recover<long>(Forward(new object[2])).Length;
    }

    public static int Multiple()
    {
        var left = Unsafe.As<int[]>(Forward(new int[9]));
        var right = Unsafe.As<uint[]>(Forward(new uint[13]));
        return (left.Length + right.Length) ^ 0x57a81c28;
    }

    private static class UserUnsafe
    {
        public static T As<T>(object value) where T : class => null;
    }

    public static int Ordinary() => UserUnsafe.As<int[]>(new int[1]) == null ? 73 : -1;
}
