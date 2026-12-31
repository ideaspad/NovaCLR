using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Intrinsics;

[StructLayout(LayoutKind.Sequential)]
public struct Sequential<T>
{
    public byte Head;
    public T Body;
    public byte Tail;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
public struct Packed<T>
{
    public byte Head;
    public T Body;
    public byte Tail;
}

namespace Untrusted
{
    [StructLayout(LayoutKind.Sequential, Size = 16)]
    public struct Vector128<T>
    {
        public Vector64<T> Low;
        public Vector64<T> High;
    }
}

public struct Samples
{
    public Vector64<int> Half;
    public Vector128<uint> Whole;
    public Sequential<Vector128<int>> Natural;
    public Packed<Vector128<int>> Narrow;
    public Vector128<decimal> InvalidElement;
    public Vector256<int> Wider;
    public Untrusted.Vector128<int> Ordinary;
}

public static class VectorLayout
{
    public static int Main()
    {
        Sequential<Vector128<int>> natural = default;
        Packed<Vector128<int>> narrow = default;
        Sequential<Untrusted.Vector128<int>> ordinary = default;
        return Unsafe.SizeOf<Vector64<int>>() == 8 && Unsafe.SizeOf<Vector128<uint>>() == 16 &&
            Unsafe.SizeOf<Sequential<Vector128<int>>>() == 48 &&
            Unsafe.ByteOffset(ref natural.Head, ref Unsafe.As<Vector128<int>, byte>(ref natural.Body)) == 16 &&
            Unsafe.ByteOffset(ref natural.Head, ref natural.Tail) == 32 &&
            Unsafe.SizeOf<Packed<Vector128<int>>>() == 32 &&
            Unsafe.ByteOffset(ref narrow.Head, ref Unsafe.As<Vector128<int>, byte>(ref narrow.Body)) == 8 &&
            Unsafe.ByteOffset(ref narrow.Head, ref narrow.Tail) == 24 &&
            Unsafe.SizeOf<Sequential<Untrusted.Vector128<int>>>() == 32 &&
            Unsafe.ByteOffset(ref ordinary.Head, ref ordinary.Tail) == 24 ? 0 : 1;
    }
}
