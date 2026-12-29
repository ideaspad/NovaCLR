// Generated with hardware/vector28.py. Each result incorporates actual lane values.
using System.Runtime.Intrinsics;

public static class Vector28Cases
{

    public static int Sbyte64Lanes(int x)
    {
        var value = (sbyte)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 7, (sbyte)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<sbyte>(value), 7));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<sbyte>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<sbyte>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Sbyte64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (sbyte)(seed + 0), (sbyte)(seed + 1), (sbyte)(seed + 2), (sbyte)(seed + 3),
            (sbyte)(seed + 4), (sbyte)(seed + 5), (sbyte)(seed + 6), (sbyte)(seed + 7));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 7));
        return hash;
    }

    public static int Byte64Lanes(int x)
    {
        var value = (byte)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 7, (byte)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<byte>(value), 7));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<byte>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<byte>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Byte64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (byte)(seed + 0), (byte)(seed + 1), (byte)(seed + 2), (byte)(seed + 3),
            (byte)(seed + 4), (byte)(seed + 5), (byte)(seed + 6), (byte)(seed + 7));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 7));
        return hash;
    }

    public static int Short64Lanes(int x)
    {
        var value = (short)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 3, (short)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<short>(value), 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<short>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<short>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Short64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (short)(seed + 0), (short)(seed + 1), (short)(seed + 2), (short)(seed + 3));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 3));
        return hash;
    }

    public static int Ushort64Lanes(int x)
    {
        var value = (ushort)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 3, (ushort)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<ushort>(value), 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<ushort>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<ushort>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ushort64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (ushort)(seed + 0), (ushort)(seed + 1), (ushort)(seed + 2), (ushort)(seed + 3));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 3));
        return hash;
    }

    public static int Int64Lanes(int x)
    {
        var value = (int)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 1, (int)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 1));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<int>(value), 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<int>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<int>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Int64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (int)(seed + 0), (int)(seed + 1));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 1));
        return hash;
    }

    public static int Uint64Lanes(int x)
    {
        var value = (uint)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 1, (uint)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 1));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<uint>(value), 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<uint>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<uint>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Uint64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (uint)(seed + 0), (uint)(seed + 1));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 1));
        return hash;
    }

    public static int Long64Lanes(int x)
    {
        var value = (long)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 0, (long)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<long>(value), 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<long>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<long>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ulong64Lanes(int x)
    {
        var value = (ulong)(x + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 0, (ulong)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<ulong>(value), 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<ulong>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<ulong>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Float64Lanes(int x)
    {
        var value = (float)((x & 63) + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 1, (float)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 1));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<float>(value), 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<float>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<float>(value)));
        return hash;
    }

    public static int Float64Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector64.Create(
            (float)(seed + 0), (float)(seed + 1));
        int hash = (int)(Vector64.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(value, 1));
        return hash;
    }

    public static int Double64Lanes(int x)
    {
        var value = (double)((x & 63) + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, 0, (double)(value + 3));
        int hash = (int)(Vector64.GetElement(all, 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<double>(value), 0));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<double>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<double>(value)));
        return hash;
    }

    public static int Nint64Lanes(int x)
    {
        var value = (nint)((x & 63) + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, Vector64<nint>.Count - 1, (nint)(value + 3));
        int hash = (int)(Vector64.GetElement(all, Vector64<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, Vector64<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<nint>(value), Vector64<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<nint>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<nint>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nuint64Lanes(int x)
    {
        var value = (nuint)((x & 63) + 11);
        var all = Vector64.Create(value);
        var scalar = Vector64.CreateScalar(value);
        var changed = Vector64.WithElement(scalar, Vector64<nuint>.Count - 1, (nuint)(value + 3));
        int hash = (int)(Vector64.GetElement(all, Vector64<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector64.GetElement(scalar, 0));
        hash = hash * 31 + (int)(Vector64.GetElement(changed, Vector64<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64.Create<nuint>(value), Vector64<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalar<nuint>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.CreateScalarUnsafe<nuint>(value)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Arithmetic64(int x)
    {
        var a = Vector64.Create((x & 63) - 13);
        var b = Vector64.Create(3);
        int hash = (int)(Vector64.ToScalar(Vector64.Add(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Subtract(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Multiply(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Divide(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.BitwiseAnd(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.BitwiseOr(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Xor(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AndNot(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Max(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Min(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Equals(a, b)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Negate(a)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Abs(a)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.OnesComplement(a)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Multiply(a, 3)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Multiply(3, a)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Divide(a, 3)));
        hash = hash * 31 + (int)(Vector64.Sum(a));
        hash = hash * 31 + (int)(Vector64.Dot(a, b));
        hash = hash * 31 + (int)(Vector64.EqualsAll(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector64.EqualsAny(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64<int>.Zero));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64<int>.One));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64<int>.AllBitsSet));
        return hash;
    }

    public static int Operators64(int x)
    {
        var a = Vector64.Create((x & 63) - 13);
        var b = Vector64.Create(3);
        int hash = (int)(Vector64.ToScalar(a + b));
        hash = hash * 31 + (int)(Vector64.ToScalar(a - b));
        hash = hash * 31 + (int)(Vector64.ToScalar(a * b));
        hash = hash * 31 + (int)(Vector64.ToScalar(a * 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(3 * a));
        hash = hash * 31 + (int)(Vector64.ToScalar(a / b));
        hash = hash * 31 + (int)(Vector64.ToScalar(a / 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(a & b));
        hash = hash * 31 + (int)(Vector64.ToScalar(a | b));
        hash = hash * 31 + (int)(Vector64.ToScalar(a ^ b));
        hash = hash * 31 + (int)(Vector64.ToScalar(~a));
        hash = hash * 31 + (int)(Vector64.ToScalar(-a));
        hash = hash * 31 + (int)(Vector64.ToScalar(+a));
        hash = hash * 31 + (int)(Vector64.ToScalar(a << 2));
        hash = hash * 31 + (int)(Vector64.ToScalar(a >> 2));
        hash = hash * 31 + (int)(Vector64.ToScalar(a >>> 2));
        hash = hash * 31 + (int)(a == b ? 1 : 0);
        hash = hash * 31 + (int)(a != b ? 1 : 0);
        return hash;
    }

    public static int Reinterpret64(int x)
    {
        var bits = Vector64.Create(x);
        int hash = (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsByte(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsSByte(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsInt16(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsUInt16(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsUInt32(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsInt64(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsUInt64(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsSingle(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsDouble(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsNInt(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.AsNUInt(bits))));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.AsInt32(Vector64.As<int, byte>(bits))));
        return hash;
    }

    public static int Sequence64(int x)
    {
        var seq = Vector64.CreateSequence(x, 7);
        int hash = (int)(Vector64.GetElement(seq, 1));
        hash = hash * 31 + (int)(Vector64.GetElement(Vector64<int>.Indices, 1));
        return hash;
    }

    public static int Sbyte64Shuffle(int x)
    {
        var source = Vector64.Create((sbyte)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 7, (sbyte)((x & 15) + 47));
        var order = Vector64.Create((sbyte)7);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Byte64Shuffle(int x)
    {
        var source = Vector64.Create((byte)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 7, (byte)((x & 15) + 47));
        var order = Vector64.Create((byte)7);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Short64Shuffle(int x)
    {
        var source = Vector64.Create((short)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 3, (short)((x & 15) + 47));
        var order = Vector64.Create((short)3);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Ushort64Shuffle(int x)
    {
        var source = Vector64.Create((ushort)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 3, (ushort)((x & 15) + 47));
        var order = Vector64.Create((ushort)3);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Int64Shuffle(int x)
    {
        var source = Vector64.Create((int)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 1, (int)((x & 15) + 47));
        var order = Vector64.Create((int)1);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Uint64Shuffle(int x)
    {
        var source = Vector64.Create((uint)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 1, (uint)((x & 15) + 47));
        var order = Vector64.Create((uint)1);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Float64Shuffle(int x)
    {
        var source = Vector64.Create((float)((x & 31) + 1));
        var tail = Vector64.WithElement(source, 1, (float)((x & 15) + 47));
        var order = Vector64.Create((int)1);
        var picked = Vector64.Shuffle(tail, order);
        int hash = (int)(Vector64.ToScalar(picked));
        return hash;
    }

    public static int Sbyte64Widen(int x)
    {
        var value = Vector64.Create((sbyte)((x & 31) + 3));
        var split = Vector64.WithElement(value, 4, (sbyte)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 4));
        return hash;
    }

    public static int Byte64Widen(int x)
    {
        var value = Vector64.Create((byte)((x & 31) + 3));
        var split = Vector64.WithElement(value, 4, (byte)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 4));
        return hash;
    }

    public static int Short64Widen(int x)
    {
        var value = Vector64.Create((short)((x & 31) + 3));
        var split = Vector64.WithElement(value, 2, (short)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 2));
        return hash;
    }

    public static int Ushort64Widen(int x)
    {
        var value = Vector64.Create((ushort)((x & 31) + 3));
        var split = Vector64.WithElement(value, 2, (ushort)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 2));
        return hash;
    }

    public static int Int64Widen(int x)
    {
        var value = Vector64.Create((int)((x & 31) + 3));
        var split = Vector64.WithElement(value, 1, (int)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 1));
        return hash;
    }

    public static int Uint64Widen(int x)
    {
        var value = Vector64.Create((uint)((x & 31) + 3));
        var split = Vector64.WithElement(value, 1, (uint)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 1));
        return hash;
    }

    public static int Float64Widen(int x)
    {
        var value = Vector64.Create((float)((x & 31) + 3));
        var split = Vector64.WithElement(value, 1, (float)((x & 15) + 53));
        var low = Vector64.WidenLower(split);
        var high = Vector64.WidenUpper(split);
        var reversed = Vector64.Narrow(high, low);
        int hash = (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector64.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector64.GetElement(reversed, 1));
        return hash;
    }

    public static int Sbyte128Lanes(int x)
    {
        var value = (sbyte)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 15, (sbyte)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<sbyte>(value), 15));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<sbyte>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<sbyte>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Sbyte128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (sbyte)(seed + 0), (sbyte)(seed + 1), (sbyte)(seed + 2), (sbyte)(seed + 3),
            (sbyte)(seed + 4), (sbyte)(seed + 5), (sbyte)(seed + 6), (sbyte)(seed + 7),
            (sbyte)(seed + 8), (sbyte)(seed + 9), (sbyte)(seed + 10), (sbyte)(seed + 11),
            (sbyte)(seed + 12), (sbyte)(seed + 13), (sbyte)(seed + 14), (sbyte)(seed + 15));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 15));
        return hash;
    }

    public static int Sbyte128Halves(int x)
    {
        var left = Vector64.Create((sbyte)((x & 31) + 1));
        var right = Vector64.Create((sbyte)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<sbyte>.Count));
        return hash;
    }

    public static int Byte128Lanes(int x)
    {
        var value = (byte)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 15, (byte)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<byte>(value), 15));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<byte>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<byte>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Byte128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (byte)(seed + 0), (byte)(seed + 1), (byte)(seed + 2), (byte)(seed + 3),
            (byte)(seed + 4), (byte)(seed + 5), (byte)(seed + 6), (byte)(seed + 7),
            (byte)(seed + 8), (byte)(seed + 9), (byte)(seed + 10), (byte)(seed + 11),
            (byte)(seed + 12), (byte)(seed + 13), (byte)(seed + 14), (byte)(seed + 15));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 15));
        return hash;
    }

    public static int Byte128Halves(int x)
    {
        var left = Vector64.Create((byte)((x & 31) + 1));
        var right = Vector64.Create((byte)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<byte>.Count));
        return hash;
    }

    public static int Short128Lanes(int x)
    {
        var value = (short)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 7, (short)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<short>(value), 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<short>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<short>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Short128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (short)(seed + 0), (short)(seed + 1), (short)(seed + 2), (short)(seed + 3),
            (short)(seed + 4), (short)(seed + 5), (short)(seed + 6), (short)(seed + 7));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 7));
        return hash;
    }

    public static int Short128Halves(int x)
    {
        var left = Vector64.Create((short)((x & 31) + 1));
        var right = Vector64.Create((short)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<short>.Count));
        return hash;
    }

    public static int Ushort128Lanes(int x)
    {
        var value = (ushort)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 7, (ushort)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<ushort>(value), 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<ushort>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<ushort>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ushort128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (ushort)(seed + 0), (ushort)(seed + 1), (ushort)(seed + 2), (ushort)(seed + 3),
            (ushort)(seed + 4), (ushort)(seed + 5), (ushort)(seed + 6), (ushort)(seed + 7));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 7));
        return hash;
    }

    public static int Ushort128Halves(int x)
    {
        var left = Vector64.Create((ushort)((x & 31) + 1));
        var right = Vector64.Create((ushort)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<ushort>.Count));
        return hash;
    }

    public static int Int128Lanes(int x)
    {
        var value = (int)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 3, (int)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<int>(value), 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<int>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<int>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Int128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (int)(seed + 0), (int)(seed + 1), (int)(seed + 2), (int)(seed + 3));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 3));
        return hash;
    }

    public static int Int128Halves(int x)
    {
        var left = Vector64.Create((int)((x & 31) + 1));
        var right = Vector64.Create((int)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<int>.Count));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Create<int>(right, left)));
        return hash;
    }

    public static int Uint128Lanes(int x)
    {
        var value = (uint)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 3, (uint)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<uint>(value), 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<uint>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<uint>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Uint128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (uint)(seed + 0), (uint)(seed + 1), (uint)(seed + 2), (uint)(seed + 3));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 3));
        return hash;
    }

    public static int Uint128Halves(int x)
    {
        var left = Vector64.Create((uint)((x & 31) + 1));
        var right = Vector64.Create((uint)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<uint>.Count));
        return hash;
    }

    public static int Long128Lanes(int x)
    {
        var value = (long)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 1, (long)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 1));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<long>(value), 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<long>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<long>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Long128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (long)(seed + 0), (long)(seed + 1));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 1));
        return hash;
    }

    public static int Long128Halves(int x)
    {
        var left = Vector64.Create((long)((x & 31) + 1));
        var right = Vector64.Create((long)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<long>.Count));
        return hash;
    }

    public static int Ulong128Lanes(int x)
    {
        var value = (ulong)(x + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 1, (ulong)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 1));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<ulong>(value), 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<ulong>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<ulong>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ulong128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (ulong)(seed + 0), (ulong)(seed + 1));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 1));
        return hash;
    }

    public static int Ulong128Halves(int x)
    {
        var left = Vector64.Create((ulong)((x & 31) + 1));
        var right = Vector64.Create((ulong)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<ulong>.Count));
        return hash;
    }

    public static int Float128Lanes(int x)
    {
        var value = (float)((x & 63) + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 3, (float)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<float>(value), 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<float>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<float>(value)));
        return hash;
    }

    public static int Float128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (float)(seed + 0), (float)(seed + 1), (float)(seed + 2), (float)(seed + 3));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 3));
        return hash;
    }

    public static int Float128Halves(int x)
    {
        var left = Vector64.Create((float)((x & 31) + 1));
        var right = Vector64.Create((float)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<float>.Count));
        return hash;
    }

    public static int Double128Lanes(int x)
    {
        var value = (double)((x & 63) + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, 1, (double)(value + 3));
        int hash = (int)(Vector128.GetElement(all, 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, 1));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<double>(value), 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<double>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<double>(value)));
        return hash;
    }

    public static int Double128Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector128.Create(
            (double)(seed + 0), (double)(seed + 1));
        int hash = (int)(Vector128.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector128.GetElement(value, 1));
        return hash;
    }

    public static int Double128Halves(int x)
    {
        var left = Vector64.Create((double)((x & 31) + 1));
        var right = Vector64.Create((double)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<double>.Count));
        return hash;
    }

    public static int Nint128Lanes(int x)
    {
        var value = (nint)((x & 63) + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, Vector128<nint>.Count - 1, (nint)(value + 3));
        int hash = (int)(Vector128.GetElement(all, Vector128<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, Vector128<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, Vector128<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<nint>(value), Vector128<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<nint>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<nint>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nint128Halves(int x)
    {
        var left = Vector64.Create((nint)((x & 31) + 1));
        var right = Vector64.Create((nint)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<nint>.Count));
        return hash;
    }

    public static int Nuint128Lanes(int x)
    {
        var value = (nuint)((x & 63) + 11);
        var all = Vector128.Create(value);
        var scalar = Vector128.CreateScalar(value);
        var changed = Vector128.WithElement(scalar, Vector128<nuint>.Count - 1, (nuint)(value + 3));
        int hash = (int)(Vector128.GetElement(all, Vector128<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector128.GetElement(scalar, Vector128<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.GetElement(changed, Vector128<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<nuint>(value), Vector128<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalar<nuint>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.CreateScalarUnsafe<nuint>(value)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nuint128Halves(int x)
    {
        var left = Vector64.Create((nuint)((x & 31) + 1));
        var right = Vector64.Create((nuint)((x & 15) + 35));
        var pair = Vector128.Create(left, right);
        int hash = (int)(Vector128.ToScalar(pair));
        hash = hash * 31 + (int)(Vector128.GetElement(pair, Vector64<nuint>.Count));
        return hash;
    }

    public static int Arithmetic128(int x)
    {
        var a = Vector128.Create((x & 63) - 13);
        var b = Vector128.Create(3);
        int hash = (int)(Vector128.ToScalar(Vector128.Add(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Subtract(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Multiply(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Divide(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.BitwiseAnd(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.BitwiseOr(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Xor(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AndNot(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Max(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Min(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Equals(a, b)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Negate(a)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Abs(a)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.OnesComplement(a)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Multiply(a, 3)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Multiply(3, a)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Divide(a, 3)));
        hash = hash * 31 + (int)(Vector128.Sum(a));
        hash = hash * 31 + (int)(Vector128.Dot(a, b));
        hash = hash * 31 + (int)(Vector128.EqualsAll(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector128.EqualsAny(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128<int>.Zero));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128<int>.One));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128<int>.AllBitsSet));
        return hash;
    }

    public static int Operators128(int x)
    {
        var a = Vector128.Create((x & 63) - 13);
        var b = Vector128.Create(3);
        int hash = (int)(Vector128.ToScalar(a + b));
        hash = hash * 31 + (int)(Vector128.ToScalar(a - b));
        hash = hash * 31 + (int)(Vector128.ToScalar(a * b));
        hash = hash * 31 + (int)(Vector128.ToScalar(a * 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(3 * a));
        hash = hash * 31 + (int)(Vector128.ToScalar(a / b));
        hash = hash * 31 + (int)(Vector128.ToScalar(a / 3));
        hash = hash * 31 + (int)(Vector128.ToScalar(a & b));
        hash = hash * 31 + (int)(Vector128.ToScalar(a | b));
        hash = hash * 31 + (int)(Vector128.ToScalar(a ^ b));
        hash = hash * 31 + (int)(Vector128.ToScalar(~a));
        hash = hash * 31 + (int)(Vector128.ToScalar(-a));
        hash = hash * 31 + (int)(Vector128.ToScalar(+a));
        hash = hash * 31 + (int)(Vector128.ToScalar(a << 2));
        hash = hash * 31 + (int)(Vector128.ToScalar(a >> 2));
        hash = hash * 31 + (int)(Vector128.ToScalar(a >>> 2));
        hash = hash * 31 + (int)(a == b ? 1 : 0);
        hash = hash * 31 + (int)(a != b ? 1 : 0);
        return hash;
    }

    public static int Reinterpret128(int x)
    {
        var bits = Vector128.Create(x);
        int hash = (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsByte(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsSByte(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsInt16(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsUInt16(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsUInt32(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsInt64(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsUInt64(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsSingle(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsDouble(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsNInt(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.AsNUInt(bits))));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.AsInt32(Vector128.As<int, byte>(bits))));
        return hash;
    }

    public static int Sequence128(int x)
    {
        var seq = Vector128.CreateSequence(x, 7);
        var low = Vector128.GetLower(seq);
        var high = Vector128.GetUpper(seq);
        int hash = (int)(Vector128.GetElement(seq, 3));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128<int>.Indices, 3));
        hash = hash * 31 + (int)(Vector64.ToScalar(low));
        hash = hash * 31 + (int)(Vector64.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.WithLower(seq, high)));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.WithUpper(seq, low), 2));
        hash = hash * 31 + (int)(Vector128.GetElement(Vector128.Create<int>(high), 2));
        return hash;
    }

    public static int Sbyte128Shuffle(int x)
    {
        var source = Vector128.Create((sbyte)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 15, (sbyte)((x & 15) + 47));
        var order = Vector128.Create((sbyte)15);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Byte128Shuffle(int x)
    {
        var source = Vector128.Create((byte)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 15, (byte)((x & 15) + 47));
        var order = Vector128.Create((byte)15);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Short128Shuffle(int x)
    {
        var source = Vector128.Create((short)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 7, (short)((x & 15) + 47));
        var order = Vector128.Create((short)7);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Ushort128Shuffle(int x)
    {
        var source = Vector128.Create((ushort)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 7, (ushort)((x & 15) + 47));
        var order = Vector128.Create((ushort)7);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Int128Shuffle(int x)
    {
        var source = Vector128.Create((int)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 3, (int)((x & 15) + 47));
        var order = Vector128.Create((int)3);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Uint128Shuffle(int x)
    {
        var source = Vector128.Create((uint)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 3, (uint)((x & 15) + 47));
        var order = Vector128.Create((uint)3);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Long128Shuffle(int x)
    {
        var source = Vector128.Create((long)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 1, (long)((x & 15) + 47));
        var order = Vector128.Create((long)1);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Ulong128Shuffle(int x)
    {
        var source = Vector128.Create((ulong)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 1, (ulong)((x & 15) + 47));
        var order = Vector128.Create((ulong)1);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Float128Shuffle(int x)
    {
        var source = Vector128.Create((float)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 3, (float)((x & 15) + 47));
        var order = Vector128.Create((int)3);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Double128Shuffle(int x)
    {
        var source = Vector128.Create((double)((x & 31) + 1));
        var tail = Vector128.WithElement(source, 1, (double)((x & 15) + 47));
        var order = Vector128.Create((long)1);
        var picked = Vector128.Shuffle(tail, order);
        int hash = (int)(Vector128.ToScalar(picked));
        return hash;
    }

    public static int Sbyte128Widen(int x)
    {
        var value = Vector128.Create((sbyte)((x & 31) + 3));
        var split = Vector128.WithElement(value, 8, (sbyte)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 8));
        return hash;
    }

    public static int Byte128Widen(int x)
    {
        var value = Vector128.Create((byte)((x & 31) + 3));
        var split = Vector128.WithElement(value, 8, (byte)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 8));
        return hash;
    }

    public static int Short128Widen(int x)
    {
        var value = Vector128.Create((short)((x & 31) + 3));
        var split = Vector128.WithElement(value, 4, (short)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 4));
        return hash;
    }

    public static int Ushort128Widen(int x)
    {
        var value = Vector128.Create((ushort)((x & 31) + 3));
        var split = Vector128.WithElement(value, 4, (ushort)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 4));
        return hash;
    }

    public static int Int128Widen(int x)
    {
        var value = Vector128.Create((int)((x & 31) + 3));
        var split = Vector128.WithElement(value, 2, (int)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 2));
        return hash;
    }

    public static int Uint128Widen(int x)
    {
        var value = Vector128.Create((uint)((x & 31) + 3));
        var split = Vector128.WithElement(value, 2, (uint)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 2));
        return hash;
    }

    public static int Float128Widen(int x)
    {
        var value = Vector128.Create((float)((x & 31) + 3));
        var split = Vector128.WithElement(value, 2, (float)((x & 15) + 53));
        var low = Vector128.WidenLower(split);
        var high = Vector128.WidenUpper(split);
        var reversed = Vector128.Narrow(high, low);
        int hash = (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector128.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector128.GetElement(reversed, 2));
        return hash;
    }

    public static int Sbyte256Lanes(int x)
    {
        var value = (sbyte)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 31, (sbyte)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 31));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 31));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 31));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<sbyte>(value), 31));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<sbyte>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<sbyte>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Sbyte256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (sbyte)(seed + 0), (sbyte)(seed + 1), (sbyte)(seed + 2), (sbyte)(seed + 3),
            (sbyte)(seed + 4), (sbyte)(seed + 5), (sbyte)(seed + 6), (sbyte)(seed + 7),
            (sbyte)(seed + 8), (sbyte)(seed + 9), (sbyte)(seed + 10), (sbyte)(seed + 11),
            (sbyte)(seed + 12), (sbyte)(seed + 13), (sbyte)(seed + 14), (sbyte)(seed + 15),
            (sbyte)(seed + 16), (sbyte)(seed + 17), (sbyte)(seed + 18), (sbyte)(seed + 19),
            (sbyte)(seed + 20), (sbyte)(seed + 21), (sbyte)(seed + 22), (sbyte)(seed + 23),
            (sbyte)(seed + 24), (sbyte)(seed + 25), (sbyte)(seed + 26), (sbyte)(seed + 27),
            (sbyte)(seed + 28), (sbyte)(seed + 29), (sbyte)(seed + 30), (sbyte)(seed + 31));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 16));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 31));
        return hash;
    }

    public static int Sbyte256Halves(int x)
    {
        var left = Vector128.Create((sbyte)((x & 31) + 1));
        var right = Vector128.Create((sbyte)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<sbyte>.Count));
        return hash;
    }

    public static int Byte256Lanes(int x)
    {
        var value = (byte)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 31, (byte)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 31));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 31));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 31));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<byte>(value), 31));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<byte>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<byte>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Byte256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (byte)(seed + 0), (byte)(seed + 1), (byte)(seed + 2), (byte)(seed + 3),
            (byte)(seed + 4), (byte)(seed + 5), (byte)(seed + 6), (byte)(seed + 7),
            (byte)(seed + 8), (byte)(seed + 9), (byte)(seed + 10), (byte)(seed + 11),
            (byte)(seed + 12), (byte)(seed + 13), (byte)(seed + 14), (byte)(seed + 15),
            (byte)(seed + 16), (byte)(seed + 17), (byte)(seed + 18), (byte)(seed + 19),
            (byte)(seed + 20), (byte)(seed + 21), (byte)(seed + 22), (byte)(seed + 23),
            (byte)(seed + 24), (byte)(seed + 25), (byte)(seed + 26), (byte)(seed + 27),
            (byte)(seed + 28), (byte)(seed + 29), (byte)(seed + 30), (byte)(seed + 31));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 16));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 31));
        return hash;
    }

    public static int Byte256Halves(int x)
    {
        var left = Vector128.Create((byte)((x & 31) + 1));
        var right = Vector128.Create((byte)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<byte>.Count));
        return hash;
    }

    public static int Short256Lanes(int x)
    {
        var value = (short)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 15, (short)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<short>(value), 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<short>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<short>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Short256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (short)(seed + 0), (short)(seed + 1), (short)(seed + 2), (short)(seed + 3),
            (short)(seed + 4), (short)(seed + 5), (short)(seed + 6), (short)(seed + 7),
            (short)(seed + 8), (short)(seed + 9), (short)(seed + 10), (short)(seed + 11),
            (short)(seed + 12), (short)(seed + 13), (short)(seed + 14), (short)(seed + 15));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 15));
        return hash;
    }

    public static int Short256Halves(int x)
    {
        var left = Vector128.Create((short)((x & 31) + 1));
        var right = Vector128.Create((short)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<short>.Count));
        return hash;
    }

    public static int Ushort256Lanes(int x)
    {
        var value = (ushort)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 15, (ushort)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<ushort>(value), 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<ushort>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<ushort>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ushort256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (ushort)(seed + 0), (ushort)(seed + 1), (ushort)(seed + 2), (ushort)(seed + 3),
            (ushort)(seed + 4), (ushort)(seed + 5), (ushort)(seed + 6), (ushort)(seed + 7),
            (ushort)(seed + 8), (ushort)(seed + 9), (ushort)(seed + 10), (ushort)(seed + 11),
            (ushort)(seed + 12), (ushort)(seed + 13), (ushort)(seed + 14), (ushort)(seed + 15));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 15));
        return hash;
    }

    public static int Ushort256Halves(int x)
    {
        var left = Vector128.Create((ushort)((x & 31) + 1));
        var right = Vector128.Create((ushort)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<ushort>.Count));
        return hash;
    }

    public static int Int256Lanes(int x)
    {
        var value = (int)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 7, (int)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<int>(value), 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<int>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<int>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Int256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (int)(seed + 0), (int)(seed + 1), (int)(seed + 2), (int)(seed + 3),
            (int)(seed + 4), (int)(seed + 5), (int)(seed + 6), (int)(seed + 7));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 7));
        return hash;
    }

    public static int Int256Halves(int x)
    {
        var left = Vector128.Create((int)((x & 31) + 1));
        var right = Vector128.Create((int)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<int>.Count));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Create<int>(right, left)));
        return hash;
    }

    public static int Uint256Lanes(int x)
    {
        var value = (uint)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 7, (uint)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<uint>(value), 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<uint>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<uint>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Uint256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (uint)(seed + 0), (uint)(seed + 1), (uint)(seed + 2), (uint)(seed + 3),
            (uint)(seed + 4), (uint)(seed + 5), (uint)(seed + 6), (uint)(seed + 7));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 7));
        return hash;
    }

    public static int Uint256Halves(int x)
    {
        var left = Vector128.Create((uint)((x & 31) + 1));
        var right = Vector128.Create((uint)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<uint>.Count));
        return hash;
    }

    public static int Long256Lanes(int x)
    {
        var value = (long)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 3, (long)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<long>(value), 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<long>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<long>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Long256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (long)(seed + 0), (long)(seed + 1), (long)(seed + 2), (long)(seed + 3));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 3));
        return hash;
    }

    public static int Long256Halves(int x)
    {
        var left = Vector128.Create((long)((x & 31) + 1));
        var right = Vector128.Create((long)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<long>.Count));
        return hash;
    }

    public static int Ulong256Lanes(int x)
    {
        var value = (ulong)(x + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 3, (ulong)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<ulong>(value), 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<ulong>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<ulong>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ulong256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (ulong)(seed + 0), (ulong)(seed + 1), (ulong)(seed + 2), (ulong)(seed + 3));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 3));
        return hash;
    }

    public static int Ulong256Halves(int x)
    {
        var left = Vector128.Create((ulong)((x & 31) + 1));
        var right = Vector128.Create((ulong)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<ulong>.Count));
        return hash;
    }

    public static int Float256Lanes(int x)
    {
        var value = (float)((x & 63) + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 7, (float)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<float>(value), 7));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<float>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<float>(value)));
        return hash;
    }

    public static int Float256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (float)(seed + 0), (float)(seed + 1), (float)(seed + 2), (float)(seed + 3),
            (float)(seed + 4), (float)(seed + 5), (float)(seed + 6), (float)(seed + 7));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 7));
        return hash;
    }

    public static int Float256Halves(int x)
    {
        var left = Vector128.Create((float)((x & 31) + 1));
        var right = Vector128.Create((float)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<float>.Count));
        return hash;
    }

    public static int Double256Lanes(int x)
    {
        var value = (double)((x & 63) + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, 3, (double)(value + 3));
        int hash = (int)(Vector256.GetElement(all, 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, 3));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<double>(value), 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<double>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<double>(value)));
        return hash;
    }

    public static int Double256Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector256.Create(
            (double)(seed + 0), (double)(seed + 1), (double)(seed + 2), (double)(seed + 3));
        int hash = (int)(Vector256.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 2));
        hash = hash * 31 + (int)(Vector256.GetElement(value, 3));
        return hash;
    }

    public static int Double256Halves(int x)
    {
        var left = Vector128.Create((double)((x & 31) + 1));
        var right = Vector128.Create((double)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<double>.Count));
        return hash;
    }

    public static int Nint256Lanes(int x)
    {
        var value = (nint)((x & 63) + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, Vector256<nint>.Count - 1, (nint)(value + 3));
        int hash = (int)(Vector256.GetElement(all, Vector256<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, Vector256<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, Vector256<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<nint>(value), Vector256<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<nint>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<nint>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nint256Halves(int x)
    {
        var left = Vector128.Create((nint)((x & 31) + 1));
        var right = Vector128.Create((nint)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<nint>.Count));
        return hash;
    }

    public static int Nuint256Lanes(int x)
    {
        var value = (nuint)((x & 63) + 11);
        var all = Vector256.Create(value);
        var scalar = Vector256.CreateScalar(value);
        var changed = Vector256.WithElement(scalar, Vector256<nuint>.Count - 1, (nuint)(value + 3));
        int hash = (int)(Vector256.GetElement(all, Vector256<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector256.GetElement(scalar, Vector256<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.GetElement(changed, Vector256<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<nuint>(value), Vector256<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalar<nuint>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.CreateScalarUnsafe<nuint>(value)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nuint256Halves(int x)
    {
        var left = Vector128.Create((nuint)((x & 31) + 1));
        var right = Vector128.Create((nuint)((x & 15) + 35));
        var pair = Vector256.Create(left, right);
        int hash = (int)(Vector256.ToScalar(pair));
        hash = hash * 31 + (int)(Vector256.GetElement(pair, Vector128<nuint>.Count));
        return hash;
    }

    public static int Arithmetic256(int x)
    {
        var a = Vector256.Create((x & 63) - 13);
        var b = Vector256.Create(3);
        int hash = (int)(Vector256.ToScalar(Vector256.Add(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Subtract(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Multiply(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Divide(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.BitwiseAnd(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.BitwiseOr(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Xor(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AndNot(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Max(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Min(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Equals(a, b)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Negate(a)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Abs(a)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.OnesComplement(a)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Multiply(a, 3)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Multiply(3, a)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Divide(a, 3)));
        hash = hash * 31 + (int)(Vector256.Sum(a));
        hash = hash * 31 + (int)(Vector256.Dot(a, b));
        hash = hash * 31 + (int)(Vector256.EqualsAll(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector256.EqualsAny(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256<int>.Zero));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256<int>.One));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256<int>.AllBitsSet));
        return hash;
    }

    public static int Operators256(int x)
    {
        var a = Vector256.Create((x & 63) - 13);
        var b = Vector256.Create(3);
        int hash = (int)(Vector256.ToScalar(a + b));
        hash = hash * 31 + (int)(Vector256.ToScalar(a - b));
        hash = hash * 31 + (int)(Vector256.ToScalar(a * b));
        hash = hash * 31 + (int)(Vector256.ToScalar(a * 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(3 * a));
        hash = hash * 31 + (int)(Vector256.ToScalar(a / b));
        hash = hash * 31 + (int)(Vector256.ToScalar(a / 3));
        hash = hash * 31 + (int)(Vector256.ToScalar(a & b));
        hash = hash * 31 + (int)(Vector256.ToScalar(a | b));
        hash = hash * 31 + (int)(Vector256.ToScalar(a ^ b));
        hash = hash * 31 + (int)(Vector256.ToScalar(~a));
        hash = hash * 31 + (int)(Vector256.ToScalar(-a));
        hash = hash * 31 + (int)(Vector256.ToScalar(+a));
        hash = hash * 31 + (int)(Vector256.ToScalar(a << 2));
        hash = hash * 31 + (int)(Vector256.ToScalar(a >> 2));
        hash = hash * 31 + (int)(Vector256.ToScalar(a >>> 2));
        hash = hash * 31 + (int)(a == b ? 1 : 0);
        hash = hash * 31 + (int)(a != b ? 1 : 0);
        return hash;
    }

    public static int Reinterpret256(int x)
    {
        var bits = Vector256.Create(x);
        int hash = (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsByte(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsSByte(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsInt16(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsUInt16(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsUInt32(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsInt64(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsUInt64(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsSingle(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsDouble(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsNInt(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.AsNUInt(bits))));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.AsInt32(Vector256.As<int, byte>(bits))));
        return hash;
    }

    public static int Sequence256(int x)
    {
        var seq = Vector256.CreateSequence(x, 7);
        var low = Vector256.GetLower(seq);
        var high = Vector256.GetUpper(seq);
        int hash = (int)(Vector256.GetElement(seq, 7));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256<int>.Indices, 7));
        hash = hash * 31 + (int)(Vector128.ToScalar(low));
        hash = hash * 31 + (int)(Vector128.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.WithLower(seq, high)));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.WithUpper(seq, low), 4));
        hash = hash * 31 + (int)(Vector256.GetElement(Vector256.Create<int>(high), 4));
        return hash;
    }

    public static int Sbyte256Shuffle(int x)
    {
        var source = Vector256.Create((sbyte)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 31, (sbyte)((x & 15) + 47));
        var order = Vector256.Create((sbyte)31);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Byte256Shuffle(int x)
    {
        var source = Vector256.Create((byte)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 31, (byte)((x & 15) + 47));
        var order = Vector256.Create((byte)31);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Short256Shuffle(int x)
    {
        var source = Vector256.Create((short)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 15, (short)((x & 15) + 47));
        var order = Vector256.Create((short)15);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Ushort256Shuffle(int x)
    {
        var source = Vector256.Create((ushort)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 15, (ushort)((x & 15) + 47));
        var order = Vector256.Create((ushort)15);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Int256Shuffle(int x)
    {
        var source = Vector256.Create((int)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 7, (int)((x & 15) + 47));
        var order = Vector256.Create((int)7);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Uint256Shuffle(int x)
    {
        var source = Vector256.Create((uint)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 7, (uint)((x & 15) + 47));
        var order = Vector256.Create((uint)7);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Long256Shuffle(int x)
    {
        var source = Vector256.Create((long)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 3, (long)((x & 15) + 47));
        var order = Vector256.Create((long)3);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Ulong256Shuffle(int x)
    {
        var source = Vector256.Create((ulong)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 3, (ulong)((x & 15) + 47));
        var order = Vector256.Create((ulong)3);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Float256Shuffle(int x)
    {
        var source = Vector256.Create((float)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 7, (float)((x & 15) + 47));
        var order = Vector256.Create((int)7);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Double256Shuffle(int x)
    {
        var source = Vector256.Create((double)((x & 31) + 1));
        var tail = Vector256.WithElement(source, 3, (double)((x & 15) + 47));
        var order = Vector256.Create((long)3);
        var picked = Vector256.Shuffle(tail, order);
        int hash = (int)(Vector256.ToScalar(picked));
        return hash;
    }

    public static int Sbyte256Widen(int x)
    {
        var value = Vector256.Create((sbyte)((x & 31) + 3));
        var split = Vector256.WithElement(value, 16, (sbyte)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 16));
        return hash;
    }

    public static int Byte256Widen(int x)
    {
        var value = Vector256.Create((byte)((x & 31) + 3));
        var split = Vector256.WithElement(value, 16, (byte)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 16));
        return hash;
    }

    public static int Short256Widen(int x)
    {
        var value = Vector256.Create((short)((x & 31) + 3));
        var split = Vector256.WithElement(value, 8, (short)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 8));
        return hash;
    }

    public static int Ushort256Widen(int x)
    {
        var value = Vector256.Create((ushort)((x & 31) + 3));
        var split = Vector256.WithElement(value, 8, (ushort)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 8));
        return hash;
    }

    public static int Int256Widen(int x)
    {
        var value = Vector256.Create((int)((x & 31) + 3));
        var split = Vector256.WithElement(value, 4, (int)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 4));
        return hash;
    }

    public static int Uint256Widen(int x)
    {
        var value = Vector256.Create((uint)((x & 31) + 3));
        var split = Vector256.WithElement(value, 4, (uint)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 4));
        return hash;
    }

    public static int Float256Widen(int x)
    {
        var value = Vector256.Create((float)((x & 31) + 3));
        var split = Vector256.WithElement(value, 4, (float)((x & 15) + 53));
        var low = Vector256.WidenLower(split);
        var high = Vector256.WidenUpper(split);
        var reversed = Vector256.Narrow(high, low);
        int hash = (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector256.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector256.GetElement(reversed, 4));
        return hash;
    }

    public static int Sbyte512Lanes(int x)
    {
        var value = (sbyte)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 63, (sbyte)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 63));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 63));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 63));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<sbyte>(value), 63));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<sbyte>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<sbyte>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Sbyte512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (sbyte)(seed + 0), (sbyte)(seed + 1), (sbyte)(seed + 2), (sbyte)(seed + 3),
            (sbyte)(seed + 4), (sbyte)(seed + 5), (sbyte)(seed + 6), (sbyte)(seed + 7),
            (sbyte)(seed + 8), (sbyte)(seed + 9), (sbyte)(seed + 10), (sbyte)(seed + 11),
            (sbyte)(seed + 12), (sbyte)(seed + 13), (sbyte)(seed + 14), (sbyte)(seed + 15),
            (sbyte)(seed + 16), (sbyte)(seed + 17), (sbyte)(seed + 18), (sbyte)(seed + 19),
            (sbyte)(seed + 20), (sbyte)(seed + 21), (sbyte)(seed + 22), (sbyte)(seed + 23),
            (sbyte)(seed + 24), (sbyte)(seed + 25), (sbyte)(seed + 26), (sbyte)(seed + 27),
            (sbyte)(seed + 28), (sbyte)(seed + 29), (sbyte)(seed + 30), (sbyte)(seed + 31),
            (sbyte)(seed + 32), (sbyte)(seed + 33), (sbyte)(seed + 34), (sbyte)(seed + 35),
            (sbyte)(seed + 36), (sbyte)(seed + 37), (sbyte)(seed + 38), (sbyte)(seed + 39),
            (sbyte)(seed + 40), (sbyte)(seed + 41), (sbyte)(seed + 42), (sbyte)(seed + 43),
            (sbyte)(seed + 44), (sbyte)(seed + 45), (sbyte)(seed + 46), (sbyte)(seed + 47),
            (sbyte)(seed + 48), (sbyte)(seed + 49), (sbyte)(seed + 50), (sbyte)(seed + 51),
            (sbyte)(seed + 52), (sbyte)(seed + 53), (sbyte)(seed + 54), (sbyte)(seed + 55),
            (sbyte)(seed + 56), (sbyte)(seed + 57), (sbyte)(seed + 58), (sbyte)(seed + 59),
            (sbyte)(seed + 60), (sbyte)(seed + 61), (sbyte)(seed + 62), (sbyte)(seed + 63));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 32));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 63));
        return hash;
    }

    public static int Sbyte512Halves(int x)
    {
        var left = Vector256.Create((sbyte)((x & 31) + 1));
        var right = Vector256.Create((sbyte)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<sbyte>.Count));
        return hash;
    }

    public static int Byte512Lanes(int x)
    {
        var value = (byte)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 63, (byte)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 63));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 63));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 63));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<byte>(value), 63));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<byte>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<byte>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Byte512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (byte)(seed + 0), (byte)(seed + 1), (byte)(seed + 2), (byte)(seed + 3),
            (byte)(seed + 4), (byte)(seed + 5), (byte)(seed + 6), (byte)(seed + 7),
            (byte)(seed + 8), (byte)(seed + 9), (byte)(seed + 10), (byte)(seed + 11),
            (byte)(seed + 12), (byte)(seed + 13), (byte)(seed + 14), (byte)(seed + 15),
            (byte)(seed + 16), (byte)(seed + 17), (byte)(seed + 18), (byte)(seed + 19),
            (byte)(seed + 20), (byte)(seed + 21), (byte)(seed + 22), (byte)(seed + 23),
            (byte)(seed + 24), (byte)(seed + 25), (byte)(seed + 26), (byte)(seed + 27),
            (byte)(seed + 28), (byte)(seed + 29), (byte)(seed + 30), (byte)(seed + 31),
            (byte)(seed + 32), (byte)(seed + 33), (byte)(seed + 34), (byte)(seed + 35),
            (byte)(seed + 36), (byte)(seed + 37), (byte)(seed + 38), (byte)(seed + 39),
            (byte)(seed + 40), (byte)(seed + 41), (byte)(seed + 42), (byte)(seed + 43),
            (byte)(seed + 44), (byte)(seed + 45), (byte)(seed + 46), (byte)(seed + 47),
            (byte)(seed + 48), (byte)(seed + 49), (byte)(seed + 50), (byte)(seed + 51),
            (byte)(seed + 52), (byte)(seed + 53), (byte)(seed + 54), (byte)(seed + 55),
            (byte)(seed + 56), (byte)(seed + 57), (byte)(seed + 58), (byte)(seed + 59),
            (byte)(seed + 60), (byte)(seed + 61), (byte)(seed + 62), (byte)(seed + 63));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 32));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 63));
        return hash;
    }

    public static int Byte512Halves(int x)
    {
        var left = Vector256.Create((byte)((x & 31) + 1));
        var right = Vector256.Create((byte)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<byte>.Count));
        return hash;
    }

    public static int Short512Lanes(int x)
    {
        var value = (short)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 31, (short)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 31));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 31));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 31));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<short>(value), 31));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<short>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<short>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Short512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (short)(seed + 0), (short)(seed + 1), (short)(seed + 2), (short)(seed + 3),
            (short)(seed + 4), (short)(seed + 5), (short)(seed + 6), (short)(seed + 7),
            (short)(seed + 8), (short)(seed + 9), (short)(seed + 10), (short)(seed + 11),
            (short)(seed + 12), (short)(seed + 13), (short)(seed + 14), (short)(seed + 15),
            (short)(seed + 16), (short)(seed + 17), (short)(seed + 18), (short)(seed + 19),
            (short)(seed + 20), (short)(seed + 21), (short)(seed + 22), (short)(seed + 23),
            (short)(seed + 24), (short)(seed + 25), (short)(seed + 26), (short)(seed + 27),
            (short)(seed + 28), (short)(seed + 29), (short)(seed + 30), (short)(seed + 31));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 16));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 31));
        return hash;
    }

    public static int Short512Halves(int x)
    {
        var left = Vector256.Create((short)((x & 31) + 1));
        var right = Vector256.Create((short)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<short>.Count));
        return hash;
    }

    public static int Ushort512Lanes(int x)
    {
        var value = (ushort)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 31, (ushort)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 31));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 31));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 31));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<ushort>(value), 31));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<ushort>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<ushort>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ushort512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (ushort)(seed + 0), (ushort)(seed + 1), (ushort)(seed + 2), (ushort)(seed + 3),
            (ushort)(seed + 4), (ushort)(seed + 5), (ushort)(seed + 6), (ushort)(seed + 7),
            (ushort)(seed + 8), (ushort)(seed + 9), (ushort)(seed + 10), (ushort)(seed + 11),
            (ushort)(seed + 12), (ushort)(seed + 13), (ushort)(seed + 14), (ushort)(seed + 15),
            (ushort)(seed + 16), (ushort)(seed + 17), (ushort)(seed + 18), (ushort)(seed + 19),
            (ushort)(seed + 20), (ushort)(seed + 21), (ushort)(seed + 22), (ushort)(seed + 23),
            (ushort)(seed + 24), (ushort)(seed + 25), (ushort)(seed + 26), (ushort)(seed + 27),
            (ushort)(seed + 28), (ushort)(seed + 29), (ushort)(seed + 30), (ushort)(seed + 31));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 16));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 31));
        return hash;
    }

    public static int Ushort512Halves(int x)
    {
        var left = Vector256.Create((ushort)((x & 31) + 1));
        var right = Vector256.Create((ushort)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<ushort>.Count));
        return hash;
    }

    public static int Int512Lanes(int x)
    {
        var value = (int)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 15, (int)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<int>(value), 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<int>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<int>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Int512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (int)(seed + 0), (int)(seed + 1), (int)(seed + 2), (int)(seed + 3),
            (int)(seed + 4), (int)(seed + 5), (int)(seed + 6), (int)(seed + 7),
            (int)(seed + 8), (int)(seed + 9), (int)(seed + 10), (int)(seed + 11),
            (int)(seed + 12), (int)(seed + 13), (int)(seed + 14), (int)(seed + 15));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 15));
        return hash;
    }

    public static int Int512Halves(int x)
    {
        var left = Vector256.Create((int)((x & 31) + 1));
        var right = Vector256.Create((int)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<int>.Count));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Create<int>(right, left)));
        return hash;
    }

    public static int Uint512Lanes(int x)
    {
        var value = (uint)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 15, (uint)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<uint>(value), 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<uint>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<uint>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Uint512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (uint)(seed + 0), (uint)(seed + 1), (uint)(seed + 2), (uint)(seed + 3),
            (uint)(seed + 4), (uint)(seed + 5), (uint)(seed + 6), (uint)(seed + 7),
            (uint)(seed + 8), (uint)(seed + 9), (uint)(seed + 10), (uint)(seed + 11),
            (uint)(seed + 12), (uint)(seed + 13), (uint)(seed + 14), (uint)(seed + 15));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 15));
        return hash;
    }

    public static int Uint512Halves(int x)
    {
        var left = Vector256.Create((uint)((x & 31) + 1));
        var right = Vector256.Create((uint)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<uint>.Count));
        return hash;
    }

    public static int Long512Lanes(int x)
    {
        var value = (long)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 7, (long)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<long>(value), 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<long>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<long>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Long512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (long)(seed + 0), (long)(seed + 1), (long)(seed + 2), (long)(seed + 3),
            (long)(seed + 4), (long)(seed + 5), (long)(seed + 6), (long)(seed + 7));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 7));
        return hash;
    }

    public static int Long512Halves(int x)
    {
        var left = Vector256.Create((long)((x & 31) + 1));
        var right = Vector256.Create((long)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<long>.Count));
        return hash;
    }

    public static int Ulong512Lanes(int x)
    {
        var value = (ulong)(x + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 7, (ulong)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<ulong>(value), 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<ulong>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<ulong>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Ulong512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (ulong)(seed + 0), (ulong)(seed + 1), (ulong)(seed + 2), (ulong)(seed + 3),
            (ulong)(seed + 4), (ulong)(seed + 5), (ulong)(seed + 6), (ulong)(seed + 7));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 7));
        return hash;
    }

    public static int Ulong512Halves(int x)
    {
        var left = Vector256.Create((ulong)((x & 31) + 1));
        var right = Vector256.Create((ulong)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<ulong>.Count));
        return hash;
    }

    public static int Float512Lanes(int x)
    {
        var value = (float)((x & 63) + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 15, (float)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 15));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<float>(value), 15));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<float>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<float>(value)));
        return hash;
    }

    public static int Float512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (float)(seed + 0), (float)(seed + 1), (float)(seed + 2), (float)(seed + 3),
            (float)(seed + 4), (float)(seed + 5), (float)(seed + 6), (float)(seed + 7),
            (float)(seed + 8), (float)(seed + 9), (float)(seed + 10), (float)(seed + 11),
            (float)(seed + 12), (float)(seed + 13), (float)(seed + 14), (float)(seed + 15));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 8));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 15));
        return hash;
    }

    public static int Float512Halves(int x)
    {
        var left = Vector256.Create((float)((x & 31) + 1));
        var right = Vector256.Create((float)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<float>.Count));
        return hash;
    }

    public static int Double512Lanes(int x)
    {
        var value = (double)((x & 63) + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, 7, (double)(value + 3));
        int hash = (int)(Vector512.GetElement(all, 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, 7));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<double>(value), 7));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<double>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<double>(value)));
        return hash;
    }

    public static int Double512Pack(int x)
    {
        int seed = (x & 31) + 1;
        var value = Vector512.Create(
            (double)(seed + 0), (double)(seed + 1), (double)(seed + 2), (double)(seed + 3),
            (double)(seed + 4), (double)(seed + 5), (double)(seed + 6), (double)(seed + 7));
        int hash = (int)(Vector512.GetElement(value, 0));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 4));
        hash = hash * 31 + (int)(Vector512.GetElement(value, 7));
        return hash;
    }

    public static int Double512Halves(int x)
    {
        var left = Vector256.Create((double)((x & 31) + 1));
        var right = Vector256.Create((double)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<double>.Count));
        return hash;
    }

    public static int Nint512Lanes(int x)
    {
        var value = (nint)((x & 63) + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, Vector512<nint>.Count - 1, (nint)(value + 3));
        int hash = (int)(Vector512.GetElement(all, Vector512<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, Vector512<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, Vector512<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<nint>(value), Vector512<nint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<nint>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<nint>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightArithmetic(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nint512Halves(int x)
    {
        var left = Vector256.Create((nint)((x & 31) + 1));
        var right = Vector256.Create((nint)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<nint>.Count));
        return hash;
    }

    public static int Nuint512Lanes(int x)
    {
        var value = (nuint)((x & 63) + 11);
        var all = Vector512.Create(value);
        var scalar = Vector512.CreateScalar(value);
        var changed = Vector512.WithElement(scalar, Vector512<nuint>.Count - 1, (nuint)(value + 3));
        int hash = (int)(Vector512.GetElement(all, Vector512<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.ToScalar(scalar));
        hash = hash * 31 + (int)(Vector512.GetElement(scalar, Vector512<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.GetElement(changed, Vector512<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe(value)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<nuint>(value), Vector512<nuint>.Count - 1));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalar<nuint>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.CreateScalarUnsafe<nuint>(value)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftLeft(all, (x & 3) + 1)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ShiftRightLogical(all, (x & 3) + 1)));
        return hash;
    }

    public static int Nuint512Halves(int x)
    {
        var left = Vector256.Create((nuint)((x & 31) + 1));
        var right = Vector256.Create((nuint)((x & 15) + 35));
        var pair = Vector512.Create(left, right);
        int hash = (int)(Vector512.ToScalar(pair));
        hash = hash * 31 + (int)(Vector512.GetElement(pair, Vector256<nuint>.Count));
        return hash;
    }

    public static int Arithmetic512(int x)
    {
        var a = Vector512.Create((x & 63) - 13);
        var b = Vector512.Create(3);
        int hash = (int)(Vector512.ToScalar(Vector512.Add(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Subtract(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Multiply(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Divide(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.BitwiseAnd(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.BitwiseOr(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Xor(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AndNot(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Max(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Min(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Equals(a, b)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Negate(a)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Abs(a)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.OnesComplement(a)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Multiply(a, 3)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Multiply(3, a)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Divide(a, 3)));
        hash = hash * 31 + (int)(Vector512.Sum(a));
        hash = hash * 31 + (int)(Vector512.Dot(a, b));
        hash = hash * 31 + (int)(Vector512.EqualsAll(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector512.EqualsAny(a, b) ? 1 : 0);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512<int>.Zero));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512<int>.One));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512<int>.AllBitsSet));
        return hash;
    }

    public static int Operators512(int x)
    {
        var a = Vector512.Create((x & 63) - 13);
        var b = Vector512.Create(3);
        int hash = (int)(Vector512.ToScalar(a + b));
        hash = hash * 31 + (int)(Vector512.ToScalar(a - b));
        hash = hash * 31 + (int)(Vector512.ToScalar(a * b));
        hash = hash * 31 + (int)(Vector512.ToScalar(a * 3));
        hash = hash * 31 + (int)(Vector512.ToScalar(3 * a));
        hash = hash * 31 + (int)(Vector512.ToScalar(a / b));
        hash = hash * 31 + (int)(Vector512.ToScalar(a / 3));
        hash = hash * 31 + (int)(Vector512.ToScalar(a & b));
        hash = hash * 31 + (int)(Vector512.ToScalar(a | b));
        hash = hash * 31 + (int)(Vector512.ToScalar(a ^ b));
        hash = hash * 31 + (int)(Vector512.ToScalar(~a));
        hash = hash * 31 + (int)(Vector512.ToScalar(-a));
        hash = hash * 31 + (int)(Vector512.ToScalar(+a));
        hash = hash * 31 + (int)(Vector512.ToScalar(a << 2));
        hash = hash * 31 + (int)(Vector512.ToScalar(a >> 2));
        hash = hash * 31 + (int)(Vector512.ToScalar(a >>> 2));
        hash = hash * 31 + (int)(a == b ? 1 : 0);
        hash = hash * 31 + (int)(a != b ? 1 : 0);
        return hash;
    }

    public static int Reinterpret512(int x)
    {
        var bits = Vector512.Create(x);
        int hash = (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsByte(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsSByte(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsInt16(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsUInt16(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsUInt32(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsInt64(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsUInt64(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsSingle(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsDouble(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsNInt(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.AsNUInt(bits))));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.AsInt32(Vector512.As<int, byte>(bits))));
        return hash;
    }

    public static int Sequence512(int x)
    {
        var seq = Vector512.CreateSequence(x, 7);
        var low = Vector512.GetLower(seq);
        var high = Vector512.GetUpper(seq);
        int hash = (int)(Vector512.GetElement(seq, 15));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512<int>.Indices, 15));
        hash = hash * 31 + (int)(Vector256.ToScalar(low));
        hash = hash * 31 + (int)(Vector256.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.WithLower(seq, high)));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.WithUpper(seq, low), 8));
        hash = hash * 31 + (int)(Vector512.GetElement(Vector512.Create<int>(high), 8));
        return hash;
    }

    public static int Sbyte512Shuffle(int x)
    {
        var source = Vector512.Create((sbyte)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 63, (sbyte)((x & 15) + 47));
        var order = Vector512.Create((sbyte)63);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Byte512Shuffle(int x)
    {
        var source = Vector512.Create((byte)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 63, (byte)((x & 15) + 47));
        var order = Vector512.Create((byte)63);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Short512Shuffle(int x)
    {
        var source = Vector512.Create((short)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 31, (short)((x & 15) + 47));
        var order = Vector512.Create((short)31);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Ushort512Shuffle(int x)
    {
        var source = Vector512.Create((ushort)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 31, (ushort)((x & 15) + 47));
        var order = Vector512.Create((ushort)31);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Int512Shuffle(int x)
    {
        var source = Vector512.Create((int)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 15, (int)((x & 15) + 47));
        var order = Vector512.Create((int)15);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Uint512Shuffle(int x)
    {
        var source = Vector512.Create((uint)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 15, (uint)((x & 15) + 47));
        var order = Vector512.Create((uint)15);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Long512Shuffle(int x)
    {
        var source = Vector512.Create((long)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 7, (long)((x & 15) + 47));
        var order = Vector512.Create((long)7);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Ulong512Shuffle(int x)
    {
        var source = Vector512.Create((ulong)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 7, (ulong)((x & 15) + 47));
        var order = Vector512.Create((ulong)7);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Float512Shuffle(int x)
    {
        var source = Vector512.Create((float)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 15, (float)((x & 15) + 47));
        var order = Vector512.Create((int)15);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Double512Shuffle(int x)
    {
        var source = Vector512.Create((double)((x & 31) + 1));
        var tail = Vector512.WithElement(source, 7, (double)((x & 15) + 47));
        var order = Vector512.Create((long)7);
        var picked = Vector512.Shuffle(tail, order);
        int hash = (int)(Vector512.ToScalar(picked));
        return hash;
    }

    public static int Sbyte512Widen(int x)
    {
        var value = Vector512.Create((sbyte)((x & 31) + 3));
        var split = Vector512.WithElement(value, 32, (sbyte)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 32));
        return hash;
    }

    public static int Byte512Widen(int x)
    {
        var value = Vector512.Create((byte)((x & 31) + 3));
        var split = Vector512.WithElement(value, 32, (byte)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 32));
        return hash;
    }

    public static int Short512Widen(int x)
    {
        var value = Vector512.Create((short)((x & 31) + 3));
        var split = Vector512.WithElement(value, 16, (short)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 16));
        return hash;
    }

    public static int Ushort512Widen(int x)
    {
        var value = Vector512.Create((ushort)((x & 31) + 3));
        var split = Vector512.WithElement(value, 16, (ushort)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 16));
        return hash;
    }

    public static int Int512Widen(int x)
    {
        var value = Vector512.Create((int)((x & 31) + 3));
        var split = Vector512.WithElement(value, 8, (int)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 8));
        return hash;
    }

    public static int Uint512Widen(int x)
    {
        var value = Vector512.Create((uint)((x & 31) + 3));
        var split = Vector512.WithElement(value, 8, (uint)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 8));
        return hash;
    }

    public static int Float512Widen(int x)
    {
        var value = Vector512.Create((float)((x & 31) + 3));
        var split = Vector512.WithElement(value, 8, (float)((x & 15) + 53));
        var low = Vector512.WidenLower(split);
        var high = Vector512.WidenUpper(split);
        var reversed = Vector512.Narrow(high, low);
        int hash = (int)(Vector512.ToScalar(low));
        hash = hash * 31 + (int)(Vector512.ToScalar(high));
        hash = hash * 31 + (int)(Vector512.ToScalar(reversed));
        hash = hash * 31 + (int)(Vector512.GetElement(reversed, 8));
        return hash;
    }
}
