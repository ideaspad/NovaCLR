#if GC_PRIMITIVE_PINS
using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static class PrimitivePins
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (GCHandle, GCHandle, WeakReference, int) Setup(int id, bool empty)
    {
        Array array = id switch
        {
            0 => new bool[] { true, false, true },
            1 => new byte[] { 0, 127, 255 },
            2 => new sbyte[] { -128, -1, 127 },
            3 => new char[] { '\0', '\uD83D', '\uDE00' },
            4 => new short[] { short.MinValue, -1, short.MaxValue },
            5 => new ushort[] { 0, 0x1234, ushort.MaxValue },
            6 => new int[] { int.MinValue, -1, int.MaxValue },
            7 => new uint[] { 0, 0x12345678, uint.MaxValue },
            8 => new long[] { long.MinValue, -1, long.MaxValue },
            9 => new ulong[] { 0, 0x123456789ABCDEF0, ulong.MaxValue },
            10 => new float[] { -0.0f, 1.5f, BitConverter.Int32BitsToSingle(0x7FC01234) },
            11 => new double[] { -0.0, 1.5, BitConverter.Int64BitsToDouble(0x7FF8000000001234) },
            12 => new nint[] { nint.MinValue, -1, nint.MaxValue },
            13 => new nuint[] { 0, 42, nuint.MaxValue },
            _ => throw new ArgumentOutOfRangeException(nameof(id))
        };
        if (empty)
            array = Array.CreateInstance(array.GetType().GetElementType()!, 0);
        int size = id >= 12 ? array.Length * IntPtr.Size : Buffer.ByteLength(array);
        return (GCHandle.Alloc(array, GCHandleType.Pinned),
                GCHandle.Alloc(array, GCHandleType.Pinned), new WeakReference(array), size);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Inspect(int id, GCHandle pin, WeakReference weak, IntPtr before, int size)
    {
        IntPtr address = pin.AddrOfPinnedObject();
        var clone = GCHandle.Alloc(((Array)pin.Target!).Clone(), GCHandleType.Pinned);
        var bytes = new byte[size];
        if (size > 0)
            Marshal.Copy(address, bytes, 0, size);
        Console.WriteLine($"pin {id} {size} {(weak.IsAlive ? 1 : 0)} " +
                          $"{(address != IntPtr.Zero ? 1 : 0)} {(address == before ? 1 : 0)} " +
                          $"{(address != clone.AddrOfPinnedObject() ? 1 : 0)} " +
                          $"{(size > 0 ? Convert.ToHexString(bytes) : "-")}");
        clone.Free();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Replace(GCHandle pin)
    {
        byte[] replacement = [0xA5];
        pin.Target = replacement;
        return new WeakReference(replacement);
    }

    private static void Run(int id, bool empty)
    {
        var (a, b, weak, size) = Setup(id, empty);
        IntPtr address = a.AddrOfPinnedObject();
        GC.Collect(0);
        a.Free();
        GC.Collect();
        Inspect(id, b, weak, address, size);
        WeakReference replacement = Replace(b);
        GC.Collect();
        Console.WriteLine($"replace {(weak.IsAlive ? 1 : 0)} {(replacement.IsAlive ? 1 : 0)} " +
                          $"{Marshal.ReadByte(b.AddrOfPinnedObject())}");
        b.Free();
        GC.Collect();
        Console.WriteLine($"free {(replacement.IsAlive ? 1 : 0)}");
    }

    public static void Main()
    {
        for (int i = 0; i < 14; ++i)
        {
            Run(i, false);
            Run(i, true);
        }
        foreach (int length in new[] { 0, 3 })
        {
            try
            {
                var invalid = GCHandle.Alloc(new object[length], GCHandleType.Pinned);
                invalid.Free();
                Console.WriteLine("unexpected success");
            }
            catch (ArgumentException error)
            {
                Console.WriteLine($"reject {length} {error.GetType().Name} {error.ParamName}");
            }
        }
    }
}
#endif
