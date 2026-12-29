using System.Runtime.Intrinsics;

public static class Vector29Cases
{
    public static int Order64(int x)
    {
        var a = Vector64.CreateSequence(x, 1);
        var b = Vector64.Create(1);
        int hash = 0;
        hash = hash * 31 + (Vector64.Sum(Vector64.MaxNative(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MinNative(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MaxNumber(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MinNumber(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MinMagnitude(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MaxMagnitude(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MinMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.MaxMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.AddSaturate(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.SubtractSaturate(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.CopySign(b, a)));
        hash = hash * 31 + (Vector64.Sum(Vector64.GreaterThan(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.LessThan(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + (Vector64.Sum(Vector64.LessThanOrEqual(a, b)));
        hash = hash * 31 + (Vector64.GreaterThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.GreaterThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.LessThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.LessThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.GreaterThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.GreaterThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.LessThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.LessThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector64.Sum(Vector64.ConditionalSelect(a, b, Vector64.Create(8))));
        hash = hash * 31 + (Vector64.Sum(Vector64.Clamp(a, b, Vector64.Create(8))));
        hash = hash * 31 + (Vector64.Sum(Vector64.ClampNative(a, b, Vector64.Create(8))));
        hash = hash * 31 + (Vector64.All(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector64.Any(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector64.None(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector64.Count(a, -1));
        hash = hash * 31 + (Vector64.IndexOf(a, -1));
        hash = hash * 31 + (Vector64.LastIndexOf(a, -1));
        hash = hash * 31 + (Vector64.AllWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector64.AnyWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector64.NoneWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector64.CountWhereAllBitsSet(a));
        hash = hash * 31 + (Vector64.IndexOfWhereAllBitsSet(a));
        hash = hash * 31 + (Vector64.LastIndexOfWhereAllBitsSet(a));
        var signs = Vector64.ExtractMostSignificantBits(Vector64.CreateSequence((sbyte)x, (sbyte)7));
        hash = hash * 31 + ((int)signs);
        hash = hash * 31 + (Vector128.Sum(Vector64.ToVector128(a)));
        hash = hash * 31 + (Vector128.ToScalar(Vector64.ToVector128Unsafe(a)));
        return hash;
    }

    public static int Classify64(int x)
    {
        var a = Vector64.Create((float)x * 0.5f);
        var b = Vector64.WithElement(a, 0, x == 0 ? float.NaN : float.NegativeInfinity);
        int hash = 0;
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsEvenInteger(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsFinite(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsInfinity(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsInteger(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsNaN(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsNegative(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsNegativeInfinity(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsNormal(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsOddInteger(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsPositive(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsPositiveInfinity(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsSubnormal(b)));
        hash = hash * 31 + ((int)Vector64.ExtractMostSignificantBits(Vector64.IsZero(b)));
        hash = hash * 31 + (Vector64.CountWhereAllBitsSet(Vector64<float>.AllBitsSet));
        hash = hash * 31 + (Vector64.Count(Vector64<float>.AllBitsSet, float.NaN));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Round(Vector64.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Ceiling(Vector64.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Floor(Vector64.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Truncate(Vector64.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Sqrt(Vector64.Create((float)(x & 255)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Round(Vector64.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Ceiling(Vector64.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Floor(Vector64.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Truncate(Vector64.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.Sqrt(Vector64.Create((double)(x & 255)))));
        return hash;
    }

    public static int Saturate64(int x)
    {
        int hash = 0;
        var shortLanes = Vector64.NarrowWithSaturation(Vector64.Create((short)x), Vector64.Create(short.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(shortLanes, 3));
        hash = hash * 31 + ((int)Vector64.GetElement(shortLanes, 4));
        var ushortLanes = Vector64.NarrowWithSaturation(Vector64.Create((ushort)x), Vector64.Create(ushort.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(ushortLanes, 3));
        hash = hash * 31 + ((int)Vector64.GetElement(ushortLanes, 4));
        var intLanes = Vector64.NarrowWithSaturation(Vector64.Create((int)x), Vector64.Create(int.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(intLanes, 1));
        hash = hash * 31 + ((int)Vector64.GetElement(intLanes, 2));
        var uintLanes = Vector64.NarrowWithSaturation(Vector64.Create((uint)x), Vector64.Create(uint.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(uintLanes, 1));
        hash = hash * 31 + ((int)Vector64.GetElement(uintLanes, 2));
        var longLanes = Vector64.NarrowWithSaturation(Vector64.Create((long)x), Vector64.Create(long.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(longLanes, 0));
        hash = hash * 31 + ((int)Vector64.GetElement(longLanes, 1));
        var ulongLanes = Vector64.NarrowWithSaturation(Vector64.Create((ulong)x), Vector64.Create(ulong.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(ulongLanes, 0));
        hash = hash * 31 + ((int)Vector64.GetElement(ulongLanes, 1));
        var doubleLanes = Vector64.NarrowWithSaturation(Vector64.Create((double)x), Vector64.Create(double.MaxValue));
        hash = hash * 31 + ((int)Vector64.GetElement(doubleLanes, 0));
        return hash;
    }

    public static int Shuffle64(int x)
    {
        int hash = 0;
        var sbyteInput = Vector64.WithElement(Vector64.Create((sbyte)(x % 49)), 1, (sbyte)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(sbyteInput, Vector64.Create((sbyte)(x & 1)))));
        var byteInput = Vector64.WithElement(Vector64.Create((byte)(x % 49)), 1, (byte)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(byteInput, Vector64.Create((byte)(x & 1)))));
        var shortInput = Vector64.WithElement(Vector64.Create((short)(x % 49)), 1, (short)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(shortInput, Vector64.Create((short)(x & 1)))));
        var ushortInput = Vector64.WithElement(Vector64.Create((ushort)(x % 49)), 1, (ushort)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(ushortInput, Vector64.Create((ushort)(x & 1)))));
        var intInput = Vector64.WithElement(Vector64.Create((int)(x % 49)), 1, (int)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(intInput, Vector64.Create((int)(x & 1)))));
        var uintInput = Vector64.WithElement(Vector64.Create((uint)(x % 49)), 1, (uint)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(uintInput, Vector64.Create((uint)(x & 1)))));
        var floatInput = Vector64.WithElement(Vector64.Create((float)(x % 49)), 1, (float)17);
        hash = hash * 31 + ((int)Vector64.ToScalar(Vector64.ShuffleNative(floatInput, Vector64.Create((int)(x & 1)))));
        return hash;
    }

    public static int Order128(int x)
    {
        var a = Vector128.CreateSequence(x, 1);
        var b = Vector128.Create(1);
        int hash = 0;
        hash = hash * 31 + (Vector128.Sum(Vector128.MaxNative(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MinNative(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MaxNumber(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MinNumber(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MinMagnitude(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MaxMagnitude(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MinMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.MaxMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.AddSaturate(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.SubtractSaturate(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.CopySign(b, a)));
        hash = hash * 31 + (Vector128.Sum(Vector128.GreaterThan(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.LessThan(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + (Vector128.Sum(Vector128.LessThanOrEqual(a, b)));
        hash = hash * 31 + (Vector128.GreaterThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.GreaterThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.LessThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.LessThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.GreaterThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.GreaterThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.LessThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.LessThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector128.Sum(Vector128.ConditionalSelect(a, b, Vector128.Create(8))));
        hash = hash * 31 + (Vector128.Sum(Vector128.Clamp(a, b, Vector128.Create(8))));
        hash = hash * 31 + (Vector128.Sum(Vector128.ClampNative(a, b, Vector128.Create(8))));
        hash = hash * 31 + (Vector128.All(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector128.Any(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector128.None(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector128.Count(a, -1));
        hash = hash * 31 + (Vector128.IndexOf(a, -1));
        hash = hash * 31 + (Vector128.LastIndexOf(a, -1));
        hash = hash * 31 + (Vector128.AllWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector128.AnyWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector128.NoneWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector128.CountWhereAllBitsSet(a));
        hash = hash * 31 + (Vector128.IndexOfWhereAllBitsSet(a));
        hash = hash * 31 + (Vector128.LastIndexOfWhereAllBitsSet(a));
        var signs = Vector128.ExtractMostSignificantBits(Vector128.CreateSequence((sbyte)x, (sbyte)7));
        hash = hash * 31 + ((int)signs);
        hash = hash * 31 + (Vector256.Sum(Vector128.ToVector256(a)));
        hash = hash * 31 + (Vector256.ToScalar(Vector128.ToVector256Unsafe(a)));
        return hash;
    }

    public static int Classify128(int x)
    {
        var a = Vector128.Create((float)x * 0.5f);
        var b = Vector128.WithElement(a, 0, x == 0 ? float.NaN : float.NegativeInfinity);
        int hash = 0;
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsEvenInteger(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsFinite(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsInfinity(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsInteger(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsNaN(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsNegative(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsNegativeInfinity(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsNormal(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsOddInteger(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsPositive(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsPositiveInfinity(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsSubnormal(b)));
        hash = hash * 31 + ((int)Vector128.ExtractMostSignificantBits(Vector128.IsZero(b)));
        hash = hash * 31 + (Vector128.CountWhereAllBitsSet(Vector128<float>.AllBitsSet));
        hash = hash * 31 + (Vector128.Count(Vector128<float>.AllBitsSet, float.NaN));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Round(Vector128.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Ceiling(Vector128.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Floor(Vector128.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Truncate(Vector128.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Sqrt(Vector128.Create((float)(x & 255)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Round(Vector128.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Ceiling(Vector128.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Floor(Vector128.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Truncate(Vector128.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.Sqrt(Vector128.Create((double)(x & 255)))));
        return hash;
    }

    public static int Saturate128(int x)
    {
        int hash = 0;
        var shortLanes = Vector128.NarrowWithSaturation(Vector128.Create((short)x), Vector128.Create(short.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(shortLanes, 7));
        hash = hash * 31 + ((int)Vector128.GetElement(shortLanes, 8));
        var ushortLanes = Vector128.NarrowWithSaturation(Vector128.Create((ushort)x), Vector128.Create(ushort.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(ushortLanes, 7));
        hash = hash * 31 + ((int)Vector128.GetElement(ushortLanes, 8));
        var intLanes = Vector128.NarrowWithSaturation(Vector128.Create((int)x), Vector128.Create(int.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(intLanes, 3));
        hash = hash * 31 + ((int)Vector128.GetElement(intLanes, 4));
        var uintLanes = Vector128.NarrowWithSaturation(Vector128.Create((uint)x), Vector128.Create(uint.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(uintLanes, 3));
        hash = hash * 31 + ((int)Vector128.GetElement(uintLanes, 4));
        var longLanes = Vector128.NarrowWithSaturation(Vector128.Create((long)x), Vector128.Create(long.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(longLanes, 1));
        hash = hash * 31 + ((int)Vector128.GetElement(longLanes, 2));
        var ulongLanes = Vector128.NarrowWithSaturation(Vector128.Create((ulong)x), Vector128.Create(ulong.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(ulongLanes, 1));
        hash = hash * 31 + ((int)Vector128.GetElement(ulongLanes, 2));
        var doubleLanes = Vector128.NarrowWithSaturation(Vector128.Create((double)x), Vector128.Create(double.MaxValue));
        hash = hash * 31 + ((int)Vector128.GetElement(doubleLanes, 1));
        return hash;
    }

    public static int Shuffle128(int x)
    {
        int hash = 0;
        var sbyteInput = Vector128.WithElement(Vector128.Create((sbyte)(x % 49)), 1, (sbyte)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(sbyteInput, Vector128.Create((sbyte)(x & 1)))));
        var byteInput = Vector128.WithElement(Vector128.Create((byte)(x % 49)), 1, (byte)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(byteInput, Vector128.Create((byte)(x & 1)))));
        var shortInput = Vector128.WithElement(Vector128.Create((short)(x % 49)), 1, (short)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(shortInput, Vector128.Create((short)(x & 1)))));
        var ushortInput = Vector128.WithElement(Vector128.Create((ushort)(x % 49)), 1, (ushort)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(ushortInput, Vector128.Create((ushort)(x & 1)))));
        var intInput = Vector128.WithElement(Vector128.Create((int)(x % 49)), 1, (int)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(intInput, Vector128.Create((int)(x & 1)))));
        var uintInput = Vector128.WithElement(Vector128.Create((uint)(x % 49)), 1, (uint)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(uintInput, Vector128.Create((uint)(x & 1)))));
        var longInput = Vector128.WithElement(Vector128.Create((long)(x % 49)), 1, (long)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(longInput, Vector128.Create((long)(x & 1)))));
        var ulongInput = Vector128.WithElement(Vector128.Create((ulong)(x % 49)), 1, (ulong)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(ulongInput, Vector128.Create((ulong)(x & 1)))));
        var floatInput = Vector128.WithElement(Vector128.Create((float)(x % 49)), 1, (float)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(floatInput, Vector128.Create((int)(x & 1)))));
        var doubleInput = Vector128.WithElement(Vector128.Create((double)(x % 49)), 1, (double)17);
        hash = hash * 31 + ((int)Vector128.ToScalar(Vector128.ShuffleNative(doubleInput, Vector128.Create((long)(x & 1)))));
        return hash;
    }

    public static int Order256(int x)
    {
        var a = Vector256.CreateSequence(x, 1);
        var b = Vector256.Create(1);
        int hash = 0;
        hash = hash * 31 + (Vector256.Sum(Vector256.MaxNative(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MinNative(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MaxNumber(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MinNumber(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MinMagnitude(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MaxMagnitude(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MinMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.MaxMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.AddSaturate(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.SubtractSaturate(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.CopySign(b, a)));
        hash = hash * 31 + (Vector256.Sum(Vector256.GreaterThan(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.LessThan(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + (Vector256.Sum(Vector256.LessThanOrEqual(a, b)));
        hash = hash * 31 + (Vector256.GreaterThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.GreaterThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.LessThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.LessThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.GreaterThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.GreaterThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.LessThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.LessThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector256.Sum(Vector256.ConditionalSelect(a, b, Vector256.Create(8))));
        hash = hash * 31 + (Vector256.Sum(Vector256.Clamp(a, b, Vector256.Create(8))));
        hash = hash * 31 + (Vector256.Sum(Vector256.ClampNative(a, b, Vector256.Create(8))));
        hash = hash * 31 + (Vector256.All(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector256.Any(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector256.None(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector256.Count(a, -1));
        hash = hash * 31 + (Vector256.IndexOf(a, -1));
        hash = hash * 31 + (Vector256.LastIndexOf(a, -1));
        hash = hash * 31 + (Vector256.AllWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector256.AnyWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector256.NoneWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector256.CountWhereAllBitsSet(a));
        hash = hash * 31 + (Vector256.IndexOfWhereAllBitsSet(a));
        hash = hash * 31 + (Vector256.LastIndexOfWhereAllBitsSet(a));
        var signs = Vector256.ExtractMostSignificantBits(Vector256.CreateSequence((sbyte)x, (sbyte)7));
        hash = hash * 31 + ((int)signs);
        hash = hash * 31 + (Vector512.Sum(Vector256.ToVector512(a)));
        hash = hash * 31 + (Vector512.ToScalar(Vector256.ToVector512Unsafe(a)));
        return hash;
    }

    public static int Classify256(int x)
    {
        var a = Vector256.Create((float)x * 0.5f);
        var b = Vector256.WithElement(a, 0, x == 0 ? float.NaN : float.NegativeInfinity);
        int hash = 0;
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsEvenInteger(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsFinite(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsInfinity(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsInteger(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsNaN(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsNegative(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsNegativeInfinity(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsNormal(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsOddInteger(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsPositive(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsPositiveInfinity(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsSubnormal(b)));
        hash = hash * 31 + ((int)Vector256.ExtractMostSignificantBits(Vector256.IsZero(b)));
        hash = hash * 31 + (Vector256.CountWhereAllBitsSet(Vector256<float>.AllBitsSet));
        hash = hash * 31 + (Vector256.Count(Vector256<float>.AllBitsSet, float.NaN));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Round(Vector256.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Ceiling(Vector256.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Floor(Vector256.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Truncate(Vector256.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Sqrt(Vector256.Create((float)(x & 255)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Round(Vector256.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Ceiling(Vector256.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Floor(Vector256.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Truncate(Vector256.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.Sqrt(Vector256.Create((double)(x & 255)))));
        return hash;
    }

    public static int Saturate256(int x)
    {
        int hash = 0;
        var shortLanes = Vector256.NarrowWithSaturation(Vector256.Create((short)x), Vector256.Create(short.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(shortLanes, 15));
        hash = hash * 31 + ((int)Vector256.GetElement(shortLanes, 16));
        var ushortLanes = Vector256.NarrowWithSaturation(Vector256.Create((ushort)x), Vector256.Create(ushort.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(ushortLanes, 15));
        hash = hash * 31 + ((int)Vector256.GetElement(ushortLanes, 16));
        var intLanes = Vector256.NarrowWithSaturation(Vector256.Create((int)x), Vector256.Create(int.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(intLanes, 7));
        hash = hash * 31 + ((int)Vector256.GetElement(intLanes, 8));
        var uintLanes = Vector256.NarrowWithSaturation(Vector256.Create((uint)x), Vector256.Create(uint.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(uintLanes, 7));
        hash = hash * 31 + ((int)Vector256.GetElement(uintLanes, 8));
        var longLanes = Vector256.NarrowWithSaturation(Vector256.Create((long)x), Vector256.Create(long.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(longLanes, 3));
        hash = hash * 31 + ((int)Vector256.GetElement(longLanes, 4));
        var ulongLanes = Vector256.NarrowWithSaturation(Vector256.Create((ulong)x), Vector256.Create(ulong.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(ulongLanes, 3));
        hash = hash * 31 + ((int)Vector256.GetElement(ulongLanes, 4));
        var doubleLanes = Vector256.NarrowWithSaturation(Vector256.Create((double)x), Vector256.Create(double.MaxValue));
        hash = hash * 31 + ((int)Vector256.GetElement(doubleLanes, 3));
        return hash;
    }

    public static int Shuffle256(int x)
    {
        int hash = 0;
        var sbyteInput = Vector256.WithElement(Vector256.Create((sbyte)(x % 49)), 1, (sbyte)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(sbyteInput, Vector256.Create((sbyte)(x & 1)))));
        var byteInput = Vector256.WithElement(Vector256.Create((byte)(x % 49)), 1, (byte)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(byteInput, Vector256.Create((byte)(x & 1)))));
        var shortInput = Vector256.WithElement(Vector256.Create((short)(x % 49)), 1, (short)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(shortInput, Vector256.Create((short)(x & 1)))));
        var ushortInput = Vector256.WithElement(Vector256.Create((ushort)(x % 49)), 1, (ushort)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(ushortInput, Vector256.Create((ushort)(x & 1)))));
        var intInput = Vector256.WithElement(Vector256.Create((int)(x % 49)), 1, (int)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(intInput, Vector256.Create((int)(x & 1)))));
        var uintInput = Vector256.WithElement(Vector256.Create((uint)(x % 49)), 1, (uint)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(uintInput, Vector256.Create((uint)(x & 1)))));
        var longInput = Vector256.WithElement(Vector256.Create((long)(x % 49)), 1, (long)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(longInput, Vector256.Create((long)(x & 1)))));
        var ulongInput = Vector256.WithElement(Vector256.Create((ulong)(x % 49)), 1, (ulong)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(ulongInput, Vector256.Create((ulong)(x & 1)))));
        var floatInput = Vector256.WithElement(Vector256.Create((float)(x % 49)), 1, (float)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(floatInput, Vector256.Create((int)(x & 1)))));
        var doubleInput = Vector256.WithElement(Vector256.Create((double)(x % 49)), 1, (double)17);
        hash = hash * 31 + ((int)Vector256.ToScalar(Vector256.ShuffleNative(doubleInput, Vector256.Create((long)(x & 1)))));
        return hash;
    }

    public static int Order512(int x)
    {
        var a = Vector512.CreateSequence(x, 1);
        var b = Vector512.Create(1);
        int hash = 0;
        hash = hash * 31 + (Vector512.Sum(Vector512.MaxNative(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MinNative(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MaxNumber(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MinNumber(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MinMagnitude(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MaxMagnitude(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MinMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.MaxMagnitudeNumber(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.AddSaturate(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.SubtractSaturate(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.CopySign(b, a)));
        hash = hash * 31 + (Vector512.Sum(Vector512.GreaterThan(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.LessThan(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.GreaterThanOrEqual(a, b)));
        hash = hash * 31 + (Vector512.Sum(Vector512.LessThanOrEqual(a, b)));
        hash = hash * 31 + (Vector512.GreaterThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.GreaterThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.LessThanAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.LessThanAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.GreaterThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.GreaterThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.LessThanOrEqualAny(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.LessThanOrEqualAll(a, b) ? 1 : 0);
        hash = hash * 31 + (Vector512.Sum(Vector512.ConditionalSelect(a, b, Vector512.Create(8))));
        hash = hash * 31 + (Vector512.Sum(Vector512.Clamp(a, b, Vector512.Create(8))));
        hash = hash * 31 + (Vector512.Sum(Vector512.ClampNative(a, b, Vector512.Create(8))));
        hash = hash * 31 + (Vector512.All(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector512.Any(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector512.None(a, -1) ? 1 : 0);
        hash = hash * 31 + (Vector512.Count(a, -1));
        hash = hash * 31 + (Vector512.IndexOf(a, -1));
        hash = hash * 31 + (Vector512.LastIndexOf(a, -1));
        hash = hash * 31 + (Vector512.AllWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector512.AnyWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector512.NoneWhereAllBitsSet(a) ? 1 : 0);
        hash = hash * 31 + (Vector512.CountWhereAllBitsSet(a));
        hash = hash * 31 + (Vector512.IndexOfWhereAllBitsSet(a));
        hash = hash * 31 + (Vector512.LastIndexOfWhereAllBitsSet(a));
        var signs = Vector512.ExtractMostSignificantBits(Vector512.CreateSequence((sbyte)x, (sbyte)7));
        hash = hash * 31 + ((int)signs);
        hash = hash * 31 + ((int)(signs >> 32));
        return hash;
    }

    public static int Classify512(int x)
    {
        var a = Vector512.Create((float)x * 0.5f);
        var b = Vector512.WithElement(a, 0, x == 0 ? float.NaN : float.NegativeInfinity);
        int hash = 0;
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsEvenInteger(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsFinite(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsInfinity(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsInteger(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsNaN(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsNegative(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsNegativeInfinity(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsNormal(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsOddInteger(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsPositive(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsPositiveInfinity(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsSubnormal(b)));
        hash = hash * 31 + ((int)Vector512.ExtractMostSignificantBits(Vector512.IsZero(b)));
        hash = hash * 31 + (Vector512.CountWhereAllBitsSet(Vector512<float>.AllBitsSet));
        hash = hash * 31 + (Vector512.Count(Vector512<float>.AllBitsSet, float.NaN));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Round(Vector512.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Ceiling(Vector512.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Floor(Vector512.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Truncate(Vector512.Create((float)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Sqrt(Vector512.Create((float)(x & 255)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Round(Vector512.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Ceiling(Vector512.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Floor(Vector512.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Truncate(Vector512.Create((double)((x % 29) + 0.5)))));
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.Sqrt(Vector512.Create((double)(x & 255)))));
        return hash;
    }

    public static int Saturate512(int x)
    {
        int hash = 0;
        var shortLanes = Vector512.NarrowWithSaturation(Vector512.Create((short)x), Vector512.Create(short.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(shortLanes, 31));
        hash = hash * 31 + ((int)Vector512.GetElement(shortLanes, 32));
        var ushortLanes = Vector512.NarrowWithSaturation(Vector512.Create((ushort)x), Vector512.Create(ushort.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(ushortLanes, 31));
        hash = hash * 31 + ((int)Vector512.GetElement(ushortLanes, 32));
        var intLanes = Vector512.NarrowWithSaturation(Vector512.Create((int)x), Vector512.Create(int.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(intLanes, 15));
        hash = hash * 31 + ((int)Vector512.GetElement(intLanes, 16));
        var uintLanes = Vector512.NarrowWithSaturation(Vector512.Create((uint)x), Vector512.Create(uint.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(uintLanes, 15));
        hash = hash * 31 + ((int)Vector512.GetElement(uintLanes, 16));
        var longLanes = Vector512.NarrowWithSaturation(Vector512.Create((long)x), Vector512.Create(long.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(longLanes, 7));
        hash = hash * 31 + ((int)Vector512.GetElement(longLanes, 8));
        var ulongLanes = Vector512.NarrowWithSaturation(Vector512.Create((ulong)x), Vector512.Create(ulong.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(ulongLanes, 7));
        hash = hash * 31 + ((int)Vector512.GetElement(ulongLanes, 8));
        var doubleLanes = Vector512.NarrowWithSaturation(Vector512.Create((double)x), Vector512.Create(double.MaxValue));
        hash = hash * 31 + ((int)Vector512.GetElement(doubleLanes, 7));
        return hash;
    }

    public static int Shuffle512(int x)
    {
        int hash = 0;
        var sbyteInput = Vector512.WithElement(Vector512.Create((sbyte)(x % 49)), 1, (sbyte)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(sbyteInput, Vector512.Create((sbyte)(x & 1)))));
        var byteInput = Vector512.WithElement(Vector512.Create((byte)(x % 49)), 1, (byte)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(byteInput, Vector512.Create((byte)(x & 1)))));
        var shortInput = Vector512.WithElement(Vector512.Create((short)(x % 49)), 1, (short)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(shortInput, Vector512.Create((short)(x & 1)))));
        var ushortInput = Vector512.WithElement(Vector512.Create((ushort)(x % 49)), 1, (ushort)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(ushortInput, Vector512.Create((ushort)(x & 1)))));
        var intInput = Vector512.WithElement(Vector512.Create((int)(x % 49)), 1, (int)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(intInput, Vector512.Create((int)(x & 1)))));
        var uintInput = Vector512.WithElement(Vector512.Create((uint)(x % 49)), 1, (uint)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(uintInput, Vector512.Create((uint)(x & 1)))));
        var longInput = Vector512.WithElement(Vector512.Create((long)(x % 49)), 1, (long)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(longInput, Vector512.Create((long)(x & 1)))));
        var ulongInput = Vector512.WithElement(Vector512.Create((ulong)(x % 49)), 1, (ulong)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(ulongInput, Vector512.Create((ulong)(x & 1)))));
        var floatInput = Vector512.WithElement(Vector512.Create((float)(x % 49)), 1, (float)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(floatInput, Vector512.Create((int)(x & 1)))));
        var doubleInput = Vector512.WithElement(Vector512.Create((double)(x % 49)), 1, (double)17);
        hash = hash * 31 + ((int)Vector512.ToScalar(Vector512.ShuffleNative(doubleInput, Vector512.Create((long)(x & 1)))));
        return hash;
    }
}
