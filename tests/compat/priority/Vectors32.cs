using System;
using System.Globalization;
using System.Numerics;
using System.Runtime.Intrinsics;

public static class Vectors32Cases
{
    public static int HashContract(int x)
    {
        var narrow = Vector64.Create(x, x + 1);
        var floats = Vector128.Create(float.NaN, -0.0f, 0.0f, x);
        var doubles = Vector256.Create(double.NaN, 0.0, -0.0, x);
        var wide = Vector512.CreateSequence(x, 1);
        var portable = Vector.Create(x);
        int value = narrow.GetHashCode() == Vector64.CreateSequence(x, 1).GetHashCode() ? 1 : 0;
        if (floats.GetHashCode() == Vector128.Create(-float.NaN, 0.0f, -0.0f, x).GetHashCode()) value += 2;
        if (doubles.GetHashCode() == Vector256.Create(-double.NaN, -0.0, 0.0, x).GetHashCode()) value += 4;
        if (wide.GetHashCode() == Vector512.Add(Vector512.Create(x), Vector512<int>.Indices).GetHashCode()) value += 8;
        if (portable.GetHashCode() == new Vector<int>(x).GetHashCode()) value += 16;
        return value;
    }

    public static int FixedText(int x)
    {
        string a = Vector64.CreateSequence((short)(x & 7), (short)-1).ToString();
        string b = Vector128.CreateSequence((float)(x & 3), 0.5f).ToString();
        string c = Vector256.CreateSequence((ulong)(x & 1), 1UL).ToString();
        string d = Vector512.CreateSequence(x, 1).ToString();
        int hash = a.Length * 31 + b.Length;
        hash = hash * 31 + c.Length;
        hash = hash * 31 + d.Length;
        hash = hash * 31 + a[1] + b[b.Length - 2] + c[c.Length - 2] + d[1];
        return hash * 31 + (a == "<0, -1, -2, -3>" ? 1 : 0);
    }

    public static int PortableText(int x)
    {
        var vector = Vector.Create((int)(x & 7));
        string plain = vector.ToString();
        string hex = vector.ToString("X4");
        string dec = vector.ToString("D3", CultureInfo.InvariantCulture);
        string real = Vector.Create((x & 3) + 0.25f).ToString("F2", CultureInfo.InvariantCulture);
        int hash = plain.Length - Vector<int>.Count * 3;
        hash = hash * 31 + hex.Length - Vector<int>.Count * 6;
        hash = hash * 31 + dec.Length - Vector<int>.Count * 5;
        hash = hash * 31 + real.Length - Vector<float>.Count * 6;
        return hash + plain[0] + hex[4] + dec[3] + real[3] + dec[dec.Length - 1];
    }

    public static int Widen64(int x)
    {
        int hash = 0;
        var bytePair = Vector64.Widen(Vector64.CreateSequence((byte)(250 + (x & 3)), (byte)3));
        hash = hash * 31 + (int)Vector64.GetElement(bytePair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(bytePair.Item2, Vector64<ushort>.Count - 1);
        var sbytePair = Vector64.Widen(Vector64.CreateSequence((sbyte)(-5 + (x & 3)), (sbyte)3));
        hash = hash * 31 + (int)Vector64.GetElement(sbytePair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(sbytePair.Item2, Vector64<short>.Count - 1);
        var ushortPair = Vector64.Widen(Vector64.CreateSequence((ushort)(65530 + (x & 3)), (ushort)3));
        hash = hash * 31 + (int)Vector64.GetElement(ushortPair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(ushortPair.Item2, Vector64<uint>.Count - 1);
        var shortPair = Vector64.Widen(Vector64.CreateSequence((short)(-5 + (x & 3)), (short)3));
        hash = hash * 31 + (int)Vector64.GetElement(shortPair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(shortPair.Item2, Vector64<int>.Count - 1);
        var uintPair = Vector64.Widen(Vector64.CreateSequence((uint)(0xfffffff0U + (x & 3)), (uint)3));
        hash = hash * 31 + (int)Vector64.GetElement(uintPair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(uintPair.Item2, Vector64<ulong>.Count - 1);
        var intPair = Vector64.Widen(Vector64.CreateSequence((int)(-5 + (x & 3)), (int)3));
        hash = hash * 31 + (int)Vector64.GetElement(intPair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(intPair.Item2, Vector64<long>.Count - 1);
        var floatPair = Vector64.Widen(Vector64.CreateSequence((float)(-0.5f + (x & 3)), (float)3));
        hash = hash * 31 + (int)Vector64.GetElement(floatPair.Item1, 0);
        hash = hash * 31 + (int)Vector64.GetElement(floatPair.Item2, Vector64<double>.Count - 1);
        return hash;
    }

    public static int SinCos64(int x)
    {
        float angle = (x % 7) * 0.125f;
        var small = Vector64.SinCos(Vector64.CreateSequence(angle, 0.25f));
        var (sin, cos) = Vector64.SinCos(Vector64.Create((double)angle));
        int hash = (int)(Vector64.GetElement(small.Item1, 0) * 1000f);
        hash = hash * 31 + (int)(Vector64.GetElement(small.Item2, Vector64<float>.Count - 1) * 1000f);
        hash = hash * 31 + (int)(Vector64.GetElement(sin, 0) * 1000.0);
        return hash * 31 + (int)(Vector64.GetElement(cos, Vector64<double>.Count - 1) * 1000.0);
    }

    public static int Widen128(int x)
    {
        int hash = 0;
        var bytePair = Vector128.Widen(Vector128.CreateSequence((byte)(250 + (x & 3)), (byte)3));
        hash = hash * 31 + (int)Vector128.GetElement(bytePair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(bytePair.Item2, Vector128<ushort>.Count - 1);
        var sbytePair = Vector128.Widen(Vector128.CreateSequence((sbyte)(-5 + (x & 3)), (sbyte)3));
        hash = hash * 31 + (int)Vector128.GetElement(sbytePair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(sbytePair.Item2, Vector128<short>.Count - 1);
        var ushortPair = Vector128.Widen(Vector128.CreateSequence((ushort)(65530 + (x & 3)), (ushort)3));
        hash = hash * 31 + (int)Vector128.GetElement(ushortPair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(ushortPair.Item2, Vector128<uint>.Count - 1);
        var shortPair = Vector128.Widen(Vector128.CreateSequence((short)(-5 + (x & 3)), (short)3));
        hash = hash * 31 + (int)Vector128.GetElement(shortPair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(shortPair.Item2, Vector128<int>.Count - 1);
        var uintPair = Vector128.Widen(Vector128.CreateSequence((uint)(0xfffffff0U + (x & 3)), (uint)3));
        hash = hash * 31 + (int)Vector128.GetElement(uintPair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(uintPair.Item2, Vector128<ulong>.Count - 1);
        var intPair = Vector128.Widen(Vector128.CreateSequence((int)(-5 + (x & 3)), (int)3));
        hash = hash * 31 + (int)Vector128.GetElement(intPair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(intPair.Item2, Vector128<long>.Count - 1);
        var floatPair = Vector128.Widen(Vector128.CreateSequence((float)(-0.5f + (x & 3)), (float)3));
        hash = hash * 31 + (int)Vector128.GetElement(floatPair.Item1, 0);
        hash = hash * 31 + (int)Vector128.GetElement(floatPair.Item2, Vector128<double>.Count - 1);
        return hash;
    }

    public static int SinCos128(int x)
    {
        float angle = (x % 7) * 0.125f;
        var small = Vector128.SinCos(Vector128.CreateSequence(angle, 0.25f));
        var (sin, cos) = Vector128.SinCos(Vector128.Create((double)angle));
        int hash = (int)(Vector128.GetElement(small.Item1, 0) * 1000f);
        hash = hash * 31 + (int)(Vector128.GetElement(small.Item2, Vector128<float>.Count - 1) * 1000f);
        hash = hash * 31 + (int)(Vector128.GetElement(sin, 0) * 1000.0);
        return hash * 31 + (int)(Vector128.GetElement(cos, Vector128<double>.Count - 1) * 1000.0);
    }

    public static int Widen256(int x)
    {
        int hash = 0;
        var bytePair = Vector256.Widen(Vector256.CreateSequence((byte)(250 + (x & 3)), (byte)3));
        hash = hash * 31 + (int)Vector256.GetElement(bytePair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(bytePair.Item2, Vector256<ushort>.Count - 1);
        var sbytePair = Vector256.Widen(Vector256.CreateSequence((sbyte)(-5 + (x & 3)), (sbyte)3));
        hash = hash * 31 + (int)Vector256.GetElement(sbytePair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(sbytePair.Item2, Vector256<short>.Count - 1);
        var ushortPair = Vector256.Widen(Vector256.CreateSequence((ushort)(65530 + (x & 3)), (ushort)3));
        hash = hash * 31 + (int)Vector256.GetElement(ushortPair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(ushortPair.Item2, Vector256<uint>.Count - 1);
        var shortPair = Vector256.Widen(Vector256.CreateSequence((short)(-5 + (x & 3)), (short)3));
        hash = hash * 31 + (int)Vector256.GetElement(shortPair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(shortPair.Item2, Vector256<int>.Count - 1);
        var uintPair = Vector256.Widen(Vector256.CreateSequence((uint)(0xfffffff0U + (x & 3)), (uint)3));
        hash = hash * 31 + (int)Vector256.GetElement(uintPair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(uintPair.Item2, Vector256<ulong>.Count - 1);
        var intPair = Vector256.Widen(Vector256.CreateSequence((int)(-5 + (x & 3)), (int)3));
        hash = hash * 31 + (int)Vector256.GetElement(intPair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(intPair.Item2, Vector256<long>.Count - 1);
        var floatPair = Vector256.Widen(Vector256.CreateSequence((float)(-0.5f + (x & 3)), (float)3));
        hash = hash * 31 + (int)Vector256.GetElement(floatPair.Item1, 0);
        hash = hash * 31 + (int)Vector256.GetElement(floatPair.Item2, Vector256<double>.Count - 1);
        return hash;
    }

    public static int SinCos256(int x)
    {
        float angle = (x % 7) * 0.125f;
        var small = Vector256.SinCos(Vector256.CreateSequence(angle, 0.25f));
        var (sin, cos) = Vector256.SinCos(Vector256.Create((double)angle));
        int hash = (int)(Vector256.GetElement(small.Item1, 0) * 1000f);
        hash = hash * 31 + (int)(Vector256.GetElement(small.Item2, Vector256<float>.Count - 1) * 1000f);
        hash = hash * 31 + (int)(Vector256.GetElement(sin, 0) * 1000.0);
        return hash * 31 + (int)(Vector256.GetElement(cos, Vector256<double>.Count - 1) * 1000.0);
    }

    public static int Widen512(int x)
    {
        int hash = 0;
        var bytePair = Vector512.Widen(Vector512.CreateSequence((byte)(250 + (x & 3)), (byte)3));
        hash = hash * 31 + (int)Vector512.GetElement(bytePair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(bytePair.Item2, Vector512<ushort>.Count - 1);
        var sbytePair = Vector512.Widen(Vector512.CreateSequence((sbyte)(-5 + (x & 3)), (sbyte)3));
        hash = hash * 31 + (int)Vector512.GetElement(sbytePair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(sbytePair.Item2, Vector512<short>.Count - 1);
        var ushortPair = Vector512.Widen(Vector512.CreateSequence((ushort)(65530 + (x & 3)), (ushort)3));
        hash = hash * 31 + (int)Vector512.GetElement(ushortPair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(ushortPair.Item2, Vector512<uint>.Count - 1);
        var shortPair = Vector512.Widen(Vector512.CreateSequence((short)(-5 + (x & 3)), (short)3));
        hash = hash * 31 + (int)Vector512.GetElement(shortPair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(shortPair.Item2, Vector512<int>.Count - 1);
        var uintPair = Vector512.Widen(Vector512.CreateSequence((uint)(0xfffffff0U + (x & 3)), (uint)3));
        hash = hash * 31 + (int)Vector512.GetElement(uintPair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(uintPair.Item2, Vector512<ulong>.Count - 1);
        var intPair = Vector512.Widen(Vector512.CreateSequence((int)(-5 + (x & 3)), (int)3));
        hash = hash * 31 + (int)Vector512.GetElement(intPair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(intPair.Item2, Vector512<long>.Count - 1);
        var floatPair = Vector512.Widen(Vector512.CreateSequence((float)(-0.5f + (x & 3)), (float)3));
        hash = hash * 31 + (int)Vector512.GetElement(floatPair.Item1, 0);
        hash = hash * 31 + (int)Vector512.GetElement(floatPair.Item2, Vector512<double>.Count - 1);
        return hash;
    }

    public static int SinCos512(int x)
    {
        float angle = (x % 7) * 0.125f;
        var small = Vector512.SinCos(Vector512.CreateSequence(angle, 0.25f));
        var (sin, cos) = Vector512.SinCos(Vector512.Create((double)angle));
        int hash = (int)(Vector512.GetElement(small.Item1, 0) * 1000f);
        hash = hash * 31 + (int)(Vector512.GetElement(small.Item2, Vector512<float>.Count - 1) * 1000f);
        hash = hash * 31 + (int)(Vector512.GetElement(sin, 0) * 1000.0);
        return hash * 31 + (int)(Vector512.GetElement(cos, Vector512<double>.Count - 1) * 1000.0);
    }

    public static int WidenNative(int x)
    {
        int hash = 0;
        Vector.Widen(Vector.CreateSequence((byte)(10 + (x & 3)), (byte)3), out var byteLo, out var byteHi);
        hash = hash * 31 + (int)Vector.GetElement(byteLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(byteHi, Vector<ushort>.Count - 1) - (Vector<ushort>.Count * 2 - 1) * 3;
        Vector.Widen(Vector.CreateSequence((sbyte)(-5 + (x & 3)), (sbyte)3), out var sbyteLo, out var sbyteHi);
        hash = hash * 31 + (int)Vector.GetElement(sbyteLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(sbyteHi, Vector<short>.Count - 1) - (Vector<short>.Count * 2 - 1) * 3;
        Vector.Widen(Vector.CreateSequence((ushort)(20000 + (x & 3)), (ushort)3), out var ushortLo, out var ushortHi);
        hash = hash * 31 + (int)Vector.GetElement(ushortLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(ushortHi, Vector<uint>.Count - 1) - (Vector<uint>.Count * 2 - 1) * 3;
        Vector.Widen(Vector.CreateSequence((short)(-5 + (x & 3)), (short)3), out var shortLo, out var shortHi);
        hash = hash * 31 + (int)Vector.GetElement(shortLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(shortHi, Vector<int>.Count - 1) - (Vector<int>.Count * 2 - 1) * 3;
        Vector.Widen(Vector.CreateSequence((uint)(100U + (x & 3)), (uint)3), out var uintLo, out var uintHi);
        hash = hash * 31 + (int)Vector.GetElement(uintLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(uintHi, Vector<ulong>.Count - 1) - (Vector<ulong>.Count * 2 - 1) * 3;
        Vector.Widen(Vector.CreateSequence((int)(-5 + (x & 3)), (int)3), out var intLo, out var intHi);
        hash = hash * 31 + (int)Vector.GetElement(intLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(intHi, Vector<long>.Count - 1) - (Vector<long>.Count * 2 - 1) * 3;
        Vector.Widen(Vector.CreateSequence((float)(0.5f + (x & 3)), (float)3), out var floatLo, out var floatHi);
        hash = hash * 31 + (int)Vector.GetElement(floatLo, 0);
        hash = hash * 31 + (int)Vector.GetElement(floatHi, Vector<double>.Count - 1) - (Vector<double>.Count * 2 - 1) * 3;
        return hash;
    }

    public static int SinCosNative(int x)
    {
        float angle = (x % 7) * 0.125f;
        var small = Vector.SinCos(Vector.CreateSequence(angle, 0.25f));
        var (sin, cos) = Vector.SinCos(Vector.Create((double)angle));
        int hash = (int)(Vector.GetElement(small.Item1, 0) * 1000f);
        hash = hash * 31 + (int)(Vector.GetElement(small.Item2, 1) * 1000f);
        hash = hash * 31 + (int)(Vector.GetElement(sin, 0) * 1000.0);
        return hash * 31 + (int)(Vector.GetElement(cos, Vector<double>.Count - 1) * 1000.0);
    }

    public static int PairCopy(int x)
    {
        var original = Vector128.Widen(Vector128.CreateSequence(x, 1));
        var copy = original;
        copy.Item1 = original.Item2;
        copy.Item2 = Vector128<long>.Zero;
        return (int)(Vector128.GetElement(original.Item1, 0) * 13 + Vector128.GetElement(copy.Item1, 1)
            - Vector128.GetElement(copy.Item2, 0) + Vector128.GetElement(original.Item2, 0));
    }

    public static int OutAlias(int x)
    {
        var source = Vector.WithElement(Vector.Create(1), Vector<int>.Count - 1, x);
        Vector<long> same;
        Vector.Widen(source, out same, out same);
        return (int)Vector.GetElement(same, Vector<long>.Count - 1);
    }

    public static int IntTransfer64(int x)
    {
        int width = Vector64<int>.Count;
        var data = new int[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (int)(x + i * 7);
        var copy = new int[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector64.LoadUnsafe(ref data[2]);
        Vector64.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector64.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector64.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int ByteTransfer64(int x)
    {
        int width = Vector64<byte>.Count;
        var data = new byte[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i * 7);
        var copy = new byte[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector64.LoadUnsafe(ref data[2]);
        Vector64.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector64.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector64.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int IntTransfer128(int x)
    {
        int width = Vector128<int>.Count;
        var data = new int[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (int)(x + i * 7);
        var copy = new int[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector128.LoadUnsafe(ref data[2]);
        Vector128.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector128.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector128.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int ByteTransfer128(int x)
    {
        int width = Vector128<byte>.Count;
        var data = new byte[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i * 7);
        var copy = new byte[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector128.LoadUnsafe(ref data[2]);
        Vector128.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector128.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector128.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int IntTransfer256(int x)
    {
        int width = Vector256<int>.Count;
        var data = new int[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (int)(x + i * 7);
        var copy = new int[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector256.LoadUnsafe(ref data[2]);
        Vector256.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector256.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector256.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int ByteTransfer256(int x)
    {
        int width = Vector256<byte>.Count;
        var data = new byte[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i * 7);
        var copy = new byte[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector256.LoadUnsafe(ref data[2]);
        Vector256.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector256.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector256.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int IntTransfer512(int x)
    {
        int width = Vector512<int>.Count;
        var data = new int[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (int)(x + i * 7);
        var copy = new int[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector512.LoadUnsafe(ref data[2]);
        Vector512.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector512.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector512.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int ByteTransfer512(int x)
    {
        int width = Vector512<byte>.Count;
        var data = new byte[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i * 7);
        var copy = new byte[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector512.LoadUnsafe(ref data[2]);
        Vector512.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector512.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector512.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int IntTransferNative(int x)
    {
        int width = Vector<int>.Count;
        var data = new int[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (int)(x + i * 7);
        var copy = new int[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector.LoadUnsafe(ref data[2]);
        Vector.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int ByteTransferNative(int x)
    {
        int width = Vector<byte>.Count;
        var data = new byte[width + 6];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i * 7);
        var copy = new byte[width + 4];
        copy[1] = 11;
        copy[width + 2] = 13;
        var first = Vector.LoadUnsafe(ref data[2]);
        Vector.StoreUnsafe(first, ref copy[1], 1);
        int hash = copy[1] + 31 * copy[width + 2];
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[i + 2];
        var second = Vector.LoadUnsafe(ref data[1], (nuint)(x & 3));
        Vector.StoreUnsafe(second, ref copy[2]);
        for (int i = 0; i < width; ++i) hash += copy[i + 2] - data[1 + (x & 3) + i];
        return hash * 31 + copy[2];
    }

    public static int WidenIndexed(int x)
    {
        var pair = Vector64.Widen(Vector64.CreateSequence(x, 1));
        return (int)(pair.Lower[0] - pair.Upper[0]);
    }

    public static int DefaultPair(int x)
    {
        (Vector128<short>, Vector128<short>) output = default;
        if ((x & 1) != 0) output = Vector128.Widen(Vector128.Create((sbyte)x));
        return Vector128.GetElement(output.Item1, 0) + Vector128.GetElement(output.Item2, 7);
    }

    public static int FormatEdges(int x)
    {
        string a = Vector64.Create(double.NaN).ToString();
        string b = Vector64.Create((sbyte)x).ToString();
        string c = new Vector<short>((short)x).ToString("X4", CultureInfo.InvariantCulture);
        return a.Length * 31 + b.Length * 17 + c[1] + c[3];
    }

    public static int ReadonlyByte(int x)
    {
        var data = new byte[16];
        data[6] = (byte)x;
        ReadOnlySpan<byte> bytes = data;
        var vector = Vector64.LoadUnsafe(in bytes[5]);
        return vector[1];
    }

    public static int ReadonlyInt(int x)
    {
        var data = new int[16];
        data[6] = x;
        ReadOnlySpan<int> span = data;
        var vector = Vector128.LoadUnsafe(in span[4], 1);
        return vector[1];
    }

    public static int SignedZero(int x)
    {
        var angles = Vector128.Create(-0.0f, float.NaN, float.PositiveInfinity, (float)(x & 7));
        var pair = Vector128.SinCos(angles);
        int hash = BitConverter.SingleToInt32Bits(Vector128.GetElement(pair.Item1, 0));
        if (float.IsNaN(Vector128.GetElement(pair.Item2, 1))) hash += 1;
        if (float.IsNaN(Vector128.GetElement(pair.Item1, 2))) hash += 2;
        return hash;
    }
}
