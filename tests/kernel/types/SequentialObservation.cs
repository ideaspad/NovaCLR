using System;
using System.Runtime.CompilerServices;
using SequentialCases;

internal static class SequentialObservation
{
    private sealed class Raw { public byte First = 0; }

    private static nint At<T>(ref byte origin, ref T field) =>
        Unsafe.ByteOffset(ref origin, ref Unsafe.As<T, byte>(ref field));

    private static void Record<T>(string name)
    {
        var p = new More<T>();
        ref var b = ref Unsafe.As<Raw>(p).First;
        Console.WriteLine($"class {name} {At(ref b, ref p.Tag)} {At(ref b, ref p.Value)} {At(ref b, ref p.Tail)} " +
            $"{At(ref b, ref p.Sub)} {At(ref b, ref p.Duration)} {At(ref b, ref p.Amount)} " +
            $"{At(ref b, ref p.First)} {At(ref b, ref p.Last)}");
        var rows = new Row<T>[2];
        ref var r = ref rows[0];
        ref var first = ref Unsafe.As<Row<T>, byte>(ref r);
        Console.WriteLine($"row {name} {Unsafe.SizeOf<Row<T>>()} {At(ref first, ref rows[1])} " +
            $"{At(ref first, ref r.Tag)} {At(ref first, ref r.Data)} {At(ref first, ref r.Clock)}");
        var pack = new Packed<Row<T>>[2];
        ref var h = ref pack[0];
        ref var q = ref Unsafe.As<Packed<Row<T>>, byte>(ref h);
        Console.WriteLine($"nested {name} {Unsafe.SizeOf<Packed<Row<T>>>()} {At(ref q, ref pack[1])} " +
            $"{At(ref q, ref h.Prefix)} {At(ref q, ref h.Item)} {At(ref q, ref h.Last)} {At(ref q, ref h.Item.Data)}");
    }

    public static void Main()
    {
        Record<int>("int");
        Record<long>("long");
        Record<object>("object");
        Record<nint>("native");
        foreach (int x in new[] { 0, -1, int.MinValue, int.MaxValue })
        {
            Console.WriteLine($"Plain {x} {Calls.Plain(x)}");
            Console.WriteLine($"Roots {x} {Calls.Roots(x)}");
        }
    }
}
