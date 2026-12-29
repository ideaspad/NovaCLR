using System;
using System.Numerics;
using System.Runtime.Intrinsics;

public static class Vector32Cases
{
    public static int Widths(int x)
    {
        int bytes = Vector<byte>.Count;
        int last = Vector<int>.Count - 1;
        var sequence = Vector.CreateSequence(x, 3);
        var changed = Vector.WithElement(sequence, last, x + 7);
        int hash = 0;
        hash = hash * 31 + (Vector<int>.IsSupported ? 1 : 0);
        hash = hash * 31 + (Vector<char>.IsSupported ? 1 : 0);
        hash = hash * 31 + (Vector.IsHardwareAccelerated ? (bytes >= 16 ? 1 : 0) : (bytes == 16 ? 1 : 0));
        hash = hash * 31 + (bytes / Vector<int>.Count);
        hash = hash * 31 + (bytes / Vector<double>.Count);
        hash = hash * 31 + (Vector.GetElement(sequence, last) - last * 3);
        hash = hash * 31 + (Vector.GetElement(changed, last));
        hash = hash * 31 + (Vector.GetElement(Vector<int>.Indices, last) - last);
        hash = hash * 31 + (Vector.ToScalar(Vector<int>.One));
        hash = hash * 31 + (Vector.ToScalar(Vector<int>.Zero));
        hash = hash * 31 + (Vector.ToScalar(Vector<int>.AllBitsSet));
        hash = hash * 31 + (Vector.ToScalar(Vector.CreateScalarUnsafe(x)));
        hash = hash * 31 + (Vector.GetElement(Vector.CreateScalar(x), 1));
        hash = hash * 31 + (Vector.Sum(Vector.CreateScalar(x)));
        hash = hash * 31 + (Vector.Dot(Vector.Create(x), Vector.CreateScalar(9)));
        return hash;
    }

    public static int Operators(int x)
    {
        var a = Vector.Create(x);
        var b = Vector.Create(2);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(a + b));
        hash = hash * 31 + (Vector.ToScalar(a - b));
        hash = hash * 31 + (Vector.ToScalar(a * b));
        hash = hash * 31 + (Vector.ToScalar(a * 3));
        hash = hash * 31 + (Vector.ToScalar(5 * a));
        hash = hash * 31 + (Vector.ToScalar(a / b));
        hash = hash * 31 + (Vector.ToScalar(a / 3));
        hash = hash * 31 + (Vector.ToScalar(a & b));
        hash = hash * 31 + (Vector.ToScalar(a | b));
        hash = hash * 31 + (Vector.ToScalar(a ^ b));
        hash = hash * 31 + (Vector.ToScalar(~a));
        hash = hash * 31 + (Vector.ToScalar(-a));
        hash = hash * 31 + (Vector.ToScalar(+a));
        hash = hash * 31 + (Vector.ToScalar(a << 2));
        hash = hash * 31 + (Vector.ToScalar(a >> 2));
        hash = hash * 31 + (Vector.ToScalar(a >>> 2));
        hash = hash * 31 + (a == b ? 1 : 0);
        hash = hash * 31 + (a != b ? 1 : 0);
        return hash;
    }

    public static int Arithmetic(int x)
    {
        var a = Vector.Create(x);
        var b = Vector.Create(3);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(Vector.Add(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Subtract(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Multiply(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Divide(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Max(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Min(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AndNot(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.BitwiseAnd(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.BitwiseOr(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Xor(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MaxNative(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MinNative(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MaxNumber(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MinNumber(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MinMagnitude(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MaxMagnitude(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MinMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.MaxMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AddSaturate(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.SubtractSaturate(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Multiply(a, 2)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Multiply(4, a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Divide(a, 2)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Abs(a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Negate(a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.OnesComplement(a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.CopySign(b, a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.Clamp(a, Vector<int>.Zero, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.ClampNative(a, Vector<int>.Zero, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.ConditionalSelect(a, b, Vector<int>.One)));
        return hash;
    }

    public static int Compare(int x)
    {
        var a = Vector.Create(x);
        var b = Vector.Create(1);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(Vector.Equals<int>(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.GreaterThan<int>(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.GreaterThanOrEqual<int>(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.LessThan<int>(a, b)));
        hash = hash * 31 + (Vector.ToScalar(Vector.LessThanOrEqual<int>(a, b)));
        hash = hash * 31 + (Vector.EqualsAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.EqualsAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.GreaterThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.GreaterThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.GreaterThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.GreaterThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.LessThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.LessThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.LessThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector.LessThanOrEqualAny(a, b) ? 1 : 0);
        return hash;
    }

    public static int MaskInt(int x)
    {
        var a = Vector.Create((int)(x % 17));
        var b = Vector.Create((int)1);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Equals(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThanOrEqual(a, b)));
        return hash;
    }

    public static int MaskLong(int x)
    {
        var a = Vector.Create((long)(x % 17));
        var b = Vector.Create((long)1);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Equals(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThanOrEqual(a, b)));
        return hash;
    }

    public static int MaskFloat(int x)
    {
        var a = Vector.Create((float)(x % 17));
        var b = Vector.Create((float)1);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Equals(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThanOrEqual(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ConditionalSelect(Vector.LessThan(a, b), a, b)));
        return hash;
    }

    public static int MaskDouble(int x)
    {
        var a = Vector.Create((double)(x % 17));
        var b = Vector.Create((double)1);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Equals(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThan(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.LessThanOrEqual(a, b)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ConditionalSelect(Vector.LessThan(a, b), a, b)));
        return hash;
    }

    public static int Search(int x)
    {
        var a = Vector.WithElement(Vector.Create(7), 1, x);
        var b = Vector.WithElement(Vector<int>.Zero, 1, x);
        int hash = 0;
        hash = hash * 31 + (Vector.All(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector.Any(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector.None(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector.Count(a, -1));
        hash = hash * 31 + (Vector.IndexOf(a, -1));
        hash = hash * 31 + (Vector.LastIndexOf(a, -1));
        hash = hash * 31 + (Vector.AllWhereAllBitsSet(b) ? 1 : 0);
        hash = hash * 31 + (Vector.AnyWhereAllBitsSet(b) ? 1 : 0);
        hash = hash * 31 + (Vector.NoneWhereAllBitsSet(b) ? 1 : 0);
        hash = hash * 31 + (Vector.CountWhereAllBitsSet(b));
        hash = hash * 31 + (Vector.IndexOfWhereAllBitsSet(b));
        hash = hash * 31 + (Vector.LastIndexOfWhereAllBitsSet(b));
        return hash;
    }

    public static int Classify(int x)
    {
        var a = Vector.Create(x == 0 ? float.NaN : (float)x * 0.5f);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsEvenInteger(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsFinite(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsInfinity(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsInteger(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsNaN(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsNegative(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsNegativeInfinity(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsNormal(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsOddInteger(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsPositive(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsPositiveInfinity(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsSubnormal(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.IsZero(a))));
        return hash;
    }

    public static int Reinterpret(int x)
    {
        var a = Vector.Create(x);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.As<int, byte>(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorByte(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorSByte(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorInt16(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorUInt16(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorInt32(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorUInt32(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorInt64(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorUInt64(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorNInt(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorNUInt(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorSingle(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32(Vector.AsVectorDouble(a))));
        return hash;
    }

    public static int Explicit(int x)
    {
        var a = Vector.Create((short)x);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<byte>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<sbyte>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<ushort>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<int>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<uint>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<long>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<ulong>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<nint>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<nuint>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<float>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<double>)a)));
        hash = hash * 31 + (Vector.ToScalar(Vector.AsVectorInt32((Vector<short>)Vector.Create(x))));
        return hash;
    }

    public static int FixedWidth(int x)
    {
        var a = Vector.Create(x);
        int hash = 0;
        hash = hash * 31 + (Vector.ToScalar(Vector128.AsVector(Vector128.AsVector128(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector256.AsVector(Vector256.AsVector256(a))));
        hash = hash * 31 + (Vector.ToScalar(Vector512.AsVector(Vector512.AsVector512(a))));
        hash = hash * 31 + (Vector128.ToScalar(Vector128.AsVector128(Vector128.AsVector(Vector128.Create(x + 4)))));
        hash = hash * 31 + (Vector256.ToScalar(Vector256.AsVector256(Vector256.AsVector(Vector256.Create(x + 4)))));
        hash = hash * 31 + (Vector512.ToScalar(Vector512.AsVector512(Vector512.AsVector(Vector512.Create(x + 4)))));
        return hash;
    }

    public static int ShiftSigned(int x)
    {
        int shift = (x & 3) + 1;
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((sbyte)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((sbyte)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightArithmetic(Vector.Create((sbyte)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((short)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((short)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightArithmetic(Vector.Create((short)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((int)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((int)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightArithmetic(Vector.Create((int)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((long)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((long)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightArithmetic(Vector.Create((long)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((nint)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((nint)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightArithmetic(Vector.Create((nint)x), shift)));
        return hash;
    }

    public static int ShiftUnsigned(int x)
    {
        int shift = (x & 3) + 1;
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((byte)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((byte)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((ushort)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((ushort)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((uint)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((uint)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((ulong)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((ulong)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftLeft(Vector.Create((nuint)x), shift)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.ShiftRightLogical(Vector.Create((nuint)x), shift)));
        return hash;
    }

    public static int ResizeSbyte(int x)
    {
        var small = Vector.Create((sbyte)(x % 17));
        var wide = Vector.Create((short)(x % 1001));
        var other = Vector.Create((short)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<sbyte>.Count - 1));
        return hash;
    }

    public static int ResizeByte(int x)
    {
        var small = Vector.Create((byte)(x % 17));
        var wide = Vector.Create((ushort)(x % 1001));
        var other = Vector.Create((ushort)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<byte>.Count - 1));
        return hash;
    }

    public static int ResizeShort(int x)
    {
        var small = Vector.Create((short)(x % 17));
        var wide = Vector.Create((int)(x % 1001));
        var other = Vector.Create((int)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<short>.Count - 1));
        return hash;
    }

    public static int ResizeUshort(int x)
    {
        var small = Vector.Create((ushort)(x % 17));
        var wide = Vector.Create((uint)(x % 1001));
        var other = Vector.Create((uint)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<ushort>.Count - 1));
        return hash;
    }

    public static int ResizeInt(int x)
    {
        var small = Vector.Create((int)(x % 17));
        var wide = Vector.Create((long)(x % 1001));
        var other = Vector.Create((long)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<int>.Count - 1));
        return hash;
    }

    public static int ResizeUint(int x)
    {
        var small = Vector.Create((uint)(x % 17));
        var wide = Vector.Create((ulong)(x % 1001));
        var other = Vector.Create((ulong)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<uint>.Count - 1));
        return hash;
    }

    public static int ResizeFloat(int x)
    {
        var small = Vector.Create((float)(x % 17));
        var wide = Vector.Create((double)(x % 1001));
        var other = Vector.Create((double)7);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenLower(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.WidenUpper(small)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Narrow(wide, other)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.NarrowWithSaturation(wide, other)));
        hash = hash * 31 + ((int)Vector.GetElement(Vector.Narrow(wide, other), Vector<float>.Count - 1));
        return hash;
    }

    public static int FloatFloat(int x)
    {
        var a = Vector.Create((x % 17) + 0.5f);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Ceiling(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Floor(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Round(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Truncate(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.SquareRoot(Vector.Abs(a))));
        return hash;
    }

    public static int FloatDouble(int x)
    {
        var a = Vector.Create((x % 17) + 0.5d);
        int hash = 0;
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Ceiling(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Floor(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Round(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.Truncate(a)));
        hash = hash * 31 + ((int)Vector.ToScalar(Vector.SquareRoot(Vector.Abs(a))));
        return hash;
    }

    public static int SingleMath(int x)
    {
        var a = Vector.Create(((x % 17) + 2.5f) * 0.25f);
        var b = Vector.Create(2.5f);
        var c = Vector.Create(0.25f);
        int hash = 0;
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Round(b, MidpointRounding.AwayFromZero)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Cos(a)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Sin(a)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Exp(a)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Log(Vector.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Log2(Vector.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.DegreesToRadians(a)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.RadiansToDegrees(a)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Hypot(a, b)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.FusedMultiplyAdd(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Lerp(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.MultiplyAddEstimate(a, b, c)) * 1000f);
        return hash;
    }

    public static int SingleConvert(int x)
    {
        var a = Vector.Create((float)x * 0.25f);
        var b = Vector.Create((float)(x & 65535) + 0.75f);
        int hash = 0;
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt32(a));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt32Native(a));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt32(Vector.Create(float.NaN)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt32(Vector.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt32(Vector.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt32(b));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt32Native(b));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt32(Vector.Create(float.NaN)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt32(Vector.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt32(Vector.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToSingle(Vector.Create((int)(x % 17))));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToSingle(Vector.Create((uint)(x % 17))));
        return hash;
    }

    public static int DoubleMath(int x)
    {
        var a = Vector.Create(((x % 17) + 2.5d) * 0.25d);
        var b = Vector.Create(2.5d);
        var c = Vector.Create(0.25d);
        int hash = 0;
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Round(b, MidpointRounding.AwayFromZero)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Cos(a)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Sin(a)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Exp(a)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Log(Vector.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Log2(Vector.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.DegreesToRadians(a)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.RadiansToDegrees(a)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Hypot(a, b)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.FusedMultiplyAdd(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.Lerp(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.MultiplyAddEstimate(a, b, c)) * 1000d);
        return hash;
    }

    public static int DoubleConvert(int x)
    {
        var a = Vector.Create((double)x * 0.25d);
        var b = Vector.Create((double)(x & 65535) + 0.75d);
        int hash = 0;
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt64(a));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt64Native(a));
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.ConvertToInt64(Vector.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt64(Vector.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.ConvertToInt64(Vector.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt64(Vector.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.ConvertToInt64(Vector.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToInt64(Vector.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt64(b));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt64Native(b));
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.ConvertToUInt64(Vector.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt64(Vector.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.ConvertToUInt64(Vector.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt64(Vector.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector.ToScalar(Vector.ConvertToUInt64(Vector.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToUInt64(Vector.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToDouble(Vector.Create((long)(x % 17))));
        hash = hash * 31 + (int)Vector.ToScalar(Vector.ConvertToDouble(Vector.Create((ulong)(x % 17))));
        return hash;
    }

    public static int ScalarCtor(int x)
    {
        var a = new Vector<int>(x);
        var b = a;
        a = new Vector<int>(x + 5);
        int last = Vector<int>.Count - 1;
        return a[0] * 31 + b[last] * 7 + new Vector<int>(x - 1)[last] +
            Vector.ToScalar(new Vector<int>(x + 3));
    }

    public static int FloatingEquals(int x)
    {
        var a = new Vector<float>(x == 0 ? float.NaN : x);
        var b = Vector.WithElement(a, 0, float.NaN);
        var c = Vector.WithElement(a, Vector<float>.Count - 1, 42f);
        return (a.Equals(b) ? 1 : 0) + (a == b ? 2 : 0) + (a.Equals(c) ? 4 : 0) +
            (a[0] == b[0] ? 8 : 0) + (new Vector<float>(0.0f).Equals(new Vector<float>(-0.0f)) ? 16 : 0);
    }

    public static int PortableBounds(int x)
    {
        var value = new Vector<int>(x);
        try
        {
            return value[x == 0 ? -1 : Vector<int>.Count];
        }
        catch (ArgumentOutOfRangeException)
        {
            return 1;
        }
        catch (IndexOutOfRangeException)
        {
            return 3;
        }
    }

    public static int FixedValue64(int x)
    {
        var value = Vector64.Create(x);
        var next = Vector64.WithElement(value, Vector64<int>.Count - 1, 1);
        var real = Vector64.Create(float.NaN);
        var other = Vector64.Create(x == 0 ? float.NaN : x);
        return value[0] * 31 + next[Vector64<int>.Count - 1] + (value.Equals(next) ? 2 : 0) +
            (real.Equals(other) ? 4 : 0) + (real == other ? 8 : 0);
    }

    public static int FixedBounds64(int x)
    {
        var value = Vector64.Create(x);
        try
        {
            return value[x == 0 ? -1 : Vector64<int>.Count];
        }
        catch (ArgumentOutOfRangeException)
        {
            return 1;
        }
        catch (IndexOutOfRangeException)
        {
            return 3;
        }
    }

    public static int FixedValue128(int x)
    {
        var value = Vector128.Create(x);
        var next = Vector128.WithElement(value, Vector128<int>.Count - 1, 1);
        var real = Vector128.Create(float.NaN);
        var other = Vector128.Create(x == 0 ? float.NaN : x);
        return value[0] * 31 + next[Vector128<int>.Count - 1] + (value.Equals(next) ? 2 : 0) +
            (real.Equals(other) ? 4 : 0) + (real == other ? 8 : 0);
    }

    public static int FixedBounds128(int x)
    {
        var value = Vector128.Create(x);
        try
        {
            return value[x == 0 ? -1 : Vector128<int>.Count];
        }
        catch (ArgumentOutOfRangeException)
        {
            return 1;
        }
        catch (IndexOutOfRangeException)
        {
            return 3;
        }
    }

    public static int FixedValue256(int x)
    {
        var value = Vector256.Create(x);
        var next = Vector256.WithElement(value, Vector256<int>.Count - 1, 1);
        var real = Vector256.Create(float.NaN);
        var other = Vector256.Create(x == 0 ? float.NaN : x);
        return value[0] * 31 + next[Vector256<int>.Count - 1] + (value.Equals(next) ? 2 : 0) +
            (real.Equals(other) ? 4 : 0) + (real == other ? 8 : 0);
    }

    public static int FixedBounds256(int x)
    {
        var value = Vector256.Create(x);
        try
        {
            return value[x == 0 ? -1 : Vector256<int>.Count];
        }
        catch (ArgumentOutOfRangeException)
        {
            return 1;
        }
        catch (IndexOutOfRangeException)
        {
            return 3;
        }
    }

    public static int FixedValue512(int x)
    {
        var value = Vector512.Create(x);
        var next = Vector512.WithElement(value, Vector512<int>.Count - 1, 1);
        var real = Vector512.Create(float.NaN);
        var other = Vector512.Create(x == 0 ? float.NaN : x);
        return value[0] * 31 + next[Vector512<int>.Count - 1] + (value.Equals(next) ? 2 : 0) +
            (real.Equals(other) ? 4 : 0) + (real == other ? 8 : 0);
    }

    public static int FixedBounds512(int x)
    {
        var value = Vector512.Create(x);
        try
        {
            return value[x == 0 ? -1 : Vector512<int>.Count];
        }
        catch (ArgumentOutOfRangeException)
        {
            return 1;
        }
        catch (IndexOutOfRangeException)
        {
            return 3;
        }
    }

    public static int PortableArray(int x)
    {
        int n = Vector<int>.Count;
        int[] values = new int[n + 2];
        values[0] = x;
        values[1] = 17;
        values[n] = x + 19;
        var first = new Vector<int>(values);
        var shifted = new Vector<int>(values, 1);
        shifted.CopyTo(values);
        int head = values[0];
        first.CopyTo(values, 2);
        return head + values[2] * 31 + values[3] * 7 + shifted[n - 1];
    }

    public static int PortableSpan(int x)
    {
        int n = Vector<int>.Count;
        int[] source = new int[n + 2];
        source[1] = x;
        source[n] = x + 7;
        var input = new ReadOnlySpan<int>(source, 1, n);
        var output = new Span<int>(source, 2, n);
        var value = new Vector<int>(input);
        var copy = Vector.Create<int>(input);
        value.CopyTo(output);
        var current = new Vector<int>(output);
        if (copy.TryCopyTo(new Span<int>(source, 0, n - 1))) return -1;
        if (!copy.TryCopyTo(output)) return -2;
        return source[2] + source[n + 1] * 3 + current[n - 1] * 5 + value[0] * 11;
    }

    public static int ByteSpan(int x)
    {
        int n = Vector<byte>.Count;
        byte[] bytes = new byte[n + 1];
        bytes[1] = (byte)x;
        bytes[2] = 76;
        bytes[4] = 129;
        ReadOnlySpan<byte> source = bytes;
        Span<byte> output = bytes;
        var first = new Vector<int>(source.Slice(1, n));
        var modified = Vector.WithElement(first, 0, x + 15);
        modified.CopyTo(output);
        int before = bytes[0] + bytes[1] * 31 + bytes[3] * 17;
        if (first.TryCopyTo(output.Slice(0, n - 1))) return -1;
        if (!first.TryCopyTo(output)) return -2;
        return first[0] + before + bytes[1] * 3 + bytes[3] * 5;
    }

    public static int ArrayBounds(int x)
    {
        var destination = new int[2];
        destination[0] = x;
        int hash = 0;
        try { hash = new Vector<int>(destination, -1)[0]; }
        catch (ArgumentOutOfRangeException) { hash += 1; }
        try { Vector<int>.One.CopyTo(destination, 2); }
        catch (ArgumentOutOfRangeException) { hash += 2; }
        try { Vector<int>.One.CopyTo(destination); }
        catch (ArgumentException) { hash += 4; }
        try { hash += Vector128.Create(destination, -1)[0]; }
        catch (ArgumentOutOfRangeException) { hash += 8; }
        try { Vector128<int>.One.CopyTo(destination, 1); }
        catch (ArgumentException) { hash += 16; }
        try { hash += new Vector<int>(new ReadOnlySpan<int>(destination))[0]; }
        catch (ArgumentOutOfRangeException) { hash += 32; }
        return hash * 31 + destination[0];
    }

    public static int Copy64(int x)
    {
        int n = Vector64<int>.Count;
        var array = new int[n + 2];
        array[0] = x;
        array[1] = x + 2;
        array[n] = x + 3;
        var normal = Vector64.Create(array);
        var offset = Vector64.Create(array, 1);
        var source = Vector64.Create<int>(new ReadOnlySpan<int>(array, 1, n));
        offset.CopyTo(array);
        int hash = array[0] * 31 + array[n - 1];
        normal.CopyTo(array, 1);
        hash = hash * 31 + array[1];
        var output = new Span<int>(array, 2, n);
        source.CopyTo(output);
        if (normal.TryCopyTo(new Span<int>(array, 0, n - 1))) return -1;
        hash = hash * 31 + array[2] + array[n + 1] * 3;
        if (!normal.TryCopyTo(output)) return -2;
        return hash * 31 + array[2] + array[3] * 5;
    }

    public static int Copy128(int x)
    {
        int n = Vector128<int>.Count;
        var array = new int[n + 2];
        array[0] = x;
        array[1] = x + 2;
        array[n] = x + 3;
        var normal = Vector128.Create(array);
        var offset = Vector128.Create(array, 1);
        var source = Vector128.Create<int>(new ReadOnlySpan<int>(array, 1, n));
        offset.CopyTo(array);
        int hash = array[0] * 31 + array[n - 1];
        normal.CopyTo(array, 1);
        hash = hash * 31 + array[1];
        var output = new Span<int>(array, 2, n);
        source.CopyTo(output);
        if (normal.TryCopyTo(new Span<int>(array, 0, n - 1))) return -1;
        hash = hash * 31 + array[2] + array[n + 1] * 3;
        if (!normal.TryCopyTo(output)) return -2;
        return hash * 31 + array[2] + array[3] * 5;
    }

    public static int Copy256(int x)
    {
        int n = Vector256<int>.Count;
        var array = new int[n + 2];
        array[0] = x;
        array[1] = x + 2;
        array[n] = x + 3;
        var normal = Vector256.Create(array);
        var offset = Vector256.Create(array, 1);
        var source = Vector256.Create<int>(new ReadOnlySpan<int>(array, 1, n));
        offset.CopyTo(array);
        int hash = array[0] * 31 + array[n - 1];
        normal.CopyTo(array, 1);
        hash = hash * 31 + array[1];
        var output = new Span<int>(array, 2, n);
        source.CopyTo(output);
        if (normal.TryCopyTo(new Span<int>(array, 0, n - 1))) return -1;
        hash = hash * 31 + array[2] + array[n + 1] * 3;
        if (!normal.TryCopyTo(output)) return -2;
        return hash * 31 + array[2] + array[3] * 5;
    }

    public static int Copy512(int x)
    {
        int n = Vector512<int>.Count;
        var array = new int[n + 2];
        array[0] = x;
        array[1] = x + 2;
        array[n] = x + 3;
        var normal = Vector512.Create(array);
        var offset = Vector512.Create(array, 1);
        var source = Vector512.Create<int>(new ReadOnlySpan<int>(array, 1, n));
        offset.CopyTo(array);
        int hash = array[0] * 31 + array[n - 1];
        normal.CopyTo(array, 1);
        hash = hash * 31 + array[1];
        var output = new Span<int>(array, 2, n);
        source.CopyTo(output);
        if (normal.TryCopyTo(new Span<int>(array, 0, n - 1))) return -1;
        hash = hash * 31 + array[2] + array[n + 1] * 3;
        if (!normal.TryCopyTo(output)) return -2;
        return hash * 31 + array[2] + array[3] * 5;
    }
}
