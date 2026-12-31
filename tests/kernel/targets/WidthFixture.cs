using System;
using System.Runtime.CompilerServices;

namespace WidthFixture;

public struct Cell
{
    public nint Number;
    public object Item;
}

public struct Twin
{
    public Cell First;
    public Cell Second;
}

public struct Pair
{
    public byte Tag;
    public object A;
    public object B;
}

public class Header
{
    public byte Lead;
    public object Parent;
}

public sealed class Leaf : Header
{
    public nint Number;
    public byte Tag;
    public Pair Pair;
    public object Child;
    public short Code;
}

public static class Cases
{
    // The scalar entry also provides a real AnyCPU plan for the descriptor test.
    public static int Step(int value) => unchecked(value * 3 + 1);

    private sealed class Raw { public byte Data = 1; }

    private static nint Offset<T>(ref byte start, ref T field) =>
        Unsafe.ByteOffset(ref start, ref Unsafe.As<T, byte>(ref field));

    public static void Main()
    {
        Console.WriteLine($"scalar {Step(7)} {Step(int.MaxValue)}");
        var array = new Twin[2];
        ref var first = ref array[0];
        ref var origin = ref Unsafe.As<Twin, byte>(ref first);
        Console.WriteLine($"twin {IntPtr.Size} {Unsafe.SizeOf<Twin>()} " +
            $"{Offset(ref origin, ref first.First.Item)} {Offset(ref origin, ref first.First.Number)} " +
            $"{Offset(ref origin, ref first.Second.Item)} {Offset(ref origin, ref first.Second.Number)} " +
            $"{Offset(ref origin, ref array[1])}");
        var leaf = new Leaf();
        ref var start = ref Unsafe.As<Raw>(leaf).Data;
        Console.WriteLine($"leaf {Offset(ref start, ref leaf.Lead)} {Offset(ref start, ref leaf.Parent)} " +
            $"{Offset(ref start, ref leaf.Number)} {Offset(ref start, ref leaf.Tag)} " +
            $"{Offset(ref start, ref leaf.Pair)} {Offset(ref start, ref leaf.Child)} {Offset(ref start, ref leaf.Code)} " +
            $"{Offset(ref start, ref leaf.Pair.A)} {Offset(ref start, ref leaf.Pair.B)} {Offset(ref start, ref leaf.Pair.Tag)}");
    }
}
