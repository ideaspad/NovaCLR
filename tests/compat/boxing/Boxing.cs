using System;
using System.Runtime.CompilerServices;

public sealed class Marker { }
public enum Choice { None, Some }

public static class BoxCases
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Read(object value) => (int)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Same(object left, object right) => left == right ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsInt(object value) => value is int ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int AsMarker(object value) => (Marker)value == null ? -3 : 7;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsDateTime(object value) => value is DateTime ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsDateTimeOffset(object value) => value is DateTimeOffset ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsDateOnly(object value) => value is DateOnly ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsTimeOnly(object value) => value is TimeOnly ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int AsNullable(object value) => (value as int?) ?? -31;

    private static int DateMask(object value) =>
        IsDateTime(value) + 2 * IsDateTimeOffset(value) + 4 * IsDateOnly(value) + 8 * IsTimeOnly(value);

    public static int IdentifyDateTime(int x) => DateMask(new DateTime((long)(uint)x));
    public static int IdentifyDateTimeOffset(int x) => DateMask(default(DateTimeOffset));
    public static int IdentifyDateOnly(int x) => DateMask(new DateOnly(2000, 1, 1 + (x & 7)));
    public static int IdentifyTimeOnly(int x) => DateMask(new TimeOnly(x & 7, 0));
    public static int IdentifyOther(int x)
    {
        if (x < 0) return DateMask(null);
        if (x == 0) return DateMask(new Marker());
        return DateMask(x);
    }

    public static int NullableMatch(int x) => AsNullable(x);
    public static int NullableMiss(int x)
    {
        if (x < 0) return AsNullable(null);
        if (x == 0) return AsNullable(new Marker());
        return AsNullable((uint)x);
    }

    public static int NullableEnum(int x) => AsNullable((Choice)x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadDateTime(object value)
    {
        DateTime copy = (DateTime)value;
        return copy.Day;
    }

    public static int UnboxDateTime(int x)
    {
        if (x < 0) return ReadDateTime(default(DateTimeOffset));
        if (x == 0) return ReadDateTime(null);
        return ReadDateTime(new DateTime(2000, 1, 1 + (x & 7)));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOptionalLong(object value)
    {
        long? item = (long?)value;
        if (!item.HasValue) return 71;
        long bits = item.GetValueOrDefault();
        return unchecked((int)(bits ^ (bits >> 32)));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOptionalFloat(object value)
    {
        float item = (value as float?) ?? -0.25f;
        if (item == 0f) return 1f / item < 0 ? 17 : 18;
        return item < 0f ? -1 : item > 0f ? 1 : 39;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOptionalDouble(object value)
    {
        double item = (value as double?) ?? 0.25d;
        if (item == 0d) return 1d / item < 0 ? 27 : 28;
        return item < 0d ? -2 : item > 0d ? 2 : 49;
    }

    public static int OptionalLong(int x)
    {
        long? item = x == 0 ? null : ((long)x << 32) | 7L;
        return ReadOptionalLong(item);
    }

    public static int OptionalLongCast(int x)
    {
        if (x < 0) return ReadOptionalLong((ulong)(uint)x);
        if (x == 0) return ReadOptionalLong(null);
        return ReadOptionalLong((long)x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOptionalULong(object value)
    {
        ulong? item = (ulong?)value;
        if (!item.HasValue) return 73;
        ulong bits = item.GetValueOrDefault();
        return unchecked((int)(bits ^ (bits >> 32)));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static object BoxOptionalULong(ulong? value) => value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CheckULong(object value)
    {
        ulong? unsigned = value as ulong?;
        long? signed = value as long?;
        return (value is ulong ? 1 : 0) + (value is long ? 2 : 0) +
            (unsigned.HasValue ? 4 : 0) + (signed.HasValue ? 8 : 0);
    }

    public static int OptionalULong(int x)
    {
        ulong? item = x == 0 ? null : ((ulong)(uint)x << 32) | 9UL;
        return ReadOptionalULong(BoxOptionalULong(item));
    }

    public static int OptionalULongCast(int x)
    {
        if (x < 0) return ReadOptionalULong((long)x);
        if (x == 0) return ReadOptionalULong(null);
        return ReadOptionalULong((ulong)(uint)x);
    }

    public static int OptionalULongIdentity(int x)
    {
        ulong bits = unchecked((ulong)(long)x);
        return CheckULong(BoxOptionalULong(bits)) + 16 * CheckULong((long)bits) +
            256 * CheckULong(BoxOptionalULong(null));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static object BoxOptionalUInt(uint? value) => value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOptionalUInt(object value) => unchecked((int)(((uint?)value) ?? 97u));

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int CheckUInt(object value)
    {
        uint? unsigned = value as uint?;
        int? signed = value as int?;
        return (value is uint ? 1 : 0) + (value is int ? 2 : 0) +
            (unsigned.HasValue ? 4 : 0) + (signed.HasValue ? 8 : 0);
    }

    public static int OptionalUInt(int x) => ReadOptionalUInt(BoxOptionalUInt(unchecked((uint)x)));

    public static int OptionalUIntCast(int x)
    {
        if (x < 0) return ReadOptionalUInt(x);
        if (x == 0) return ReadOptionalUInt(BoxOptionalUInt(null));
        return ReadOptionalUInt((uint)x);
    }

    public static int OptionalUIntIdentity(int x) =>
        CheckUInt(BoxOptionalUInt(unchecked((uint)x))) + 16 * CheckUInt(x) +
        256 * CheckUInt(BoxOptionalUInt(null));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int EqualUnsigned(uint? first, ulong? second)
    {
        ulong? widened = first;
        uint? narrowed = unchecked((uint?)second);
        return (widened == second ? 1 : 0) + (first == narrowed ? 2 : 0);
    }

    public static int OptionalUnsignedEquality(int x)
    {
        uint? first = (uint?)BoxOptionalUInt(unchecked((uint)x));
        ulong? second = (ulong?)BoxOptionalULong(unchecked((ulong)(uint)x));
        return EqualUnsigned(first, second) + 4 * EqualUnsigned(first, second + (1UL << 32)) +
            16 * EqualUnsigned(null, null) + 64 * EqualUnsigned(first, null) +
            256 * EqualUnsigned(null, second) + 1024 * EqualUnsigned(first, second ^ 1UL);
    }

    public static int OptionalFloat(int x)
    {
        float? item = x == 0 ? null : x == int.MinValue ? -0f :
            x == int.MaxValue ? float.NaN : x == 1 ? 0f : (float)x;
        return ReadOptionalFloat(item);
    }

    public static int OptionalDouble(int x)
    {
        double? item = x == 0 ? null : x == int.MinValue ? -0d :
            x == int.MaxValue ? double.NaN : x == 1 ? 0d : (double)x;
        return ReadOptionalDouble(item);
    }

    public static int OptionalMismatch(int x) =>
        100 * ReadOptionalFloat((double)x) + ReadOptionalDouble((long)x);

    public static int RoundTrip(int x) => Read(x);

    public static int Alias(int x)
    {
        object first = x;
        object second = first;
        return Same(first, second);
    }

    public static int Distinct(int x) => Same(x, x);

    public static int Copy(int x)
    {
        object boxed = x;
        int copy = Read(boxed);
        copy = unchecked(copy + 7);
        return unchecked(Read(boxed) - copy);
    }

    public static int TestInt(int x)
    {
        if (x < 0) return IsInt(new Marker());
        if (x == 0) return IsInt(null);
        return IsInt(x);
    }

    public static int Unbox(int x)
    {
        if (x < 0) return Read(new Marker());
        if (x == 0) return Read(null);
        return Read(x);
    }

    public static int Cast(int x)
    {
        if (x < 0) return AsMarker(new Marker());
        if (x == 0) return AsMarker(null);
        return AsMarker(x);
    }

    public static int BoxChar(int x) => IsInt("AB"[x & 1]);
    public static int CharAsInt(int x) => Read((int)"AB"[x & 1]);
    public static int BoxBool(int x) => IsInt((x < 0 ? "a" : "b") == "a");
    public static int BoolAsInt(int x) => Read((x < 0 ? "a" : "b") == "a" ? 1 : 0);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadChar(object value) => (char)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadBool(object value) => (bool)value ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsChar(object value) => value is char ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsBool(object value) => value is bool ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Identify(object value) =>
        IsBool(value) + 2 * IsChar(value) + 4 * IsInt(value) + 8 * IsUInt(value) +
        16 * IsSByte(value) + 32 * IsByte(value) + 64 * IsInt16(value) + 128 * IsUInt16(value);

    public static int IdentifyInt(int x) => Identify(x & 1);
    public static int IdentifyChar(int x) => Identify((char)(x & 1));
    public static int IdentifyBool(int x) => Identify((x & 1) != 0);

    // All six mismatched source/target pairs, even for identical payload bits.
    public static int CrossInt(int x)
    {
        if (x < 0) return Read((char)(x & 1));
        if (x == 0) return Read(false);
        return Read(x & 1);
    }

    public static int CrossChar(int x)
    {
        if (x < 0) return ReadChar((x & 1) != 0);
        if (x == 0) return ReadChar(0);
        return ReadChar((char)(x & 1));
    }

    public static int CrossBool(int x)
    {
        if (x < 0) return ReadBool(x & 1);
        if (x == 0) return ReadBool((char)0);
        return ReadBool(x == 1);
    }

    public static int NullChar(int x) => x == 0 ? ReadChar(null) : ReadChar(unchecked((char)x));
    public static int NullBool(int x) => x == 0 ? ReadBool(null) : ReadBool(x < 0);
    public static int BoxUInt(int x) => IsInt(unchecked((uint)x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadSByte(object value) => (sbyte)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadByte(object value) => (byte)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadInt16(object value) => (short)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadUInt16(object value) => (ushort)value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadUInt(object value) => unchecked((int)(uint)value);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsSByte(object value) => value is sbyte ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsByte(object value) => value is byte ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsInt16(object value) => value is short ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsUInt16(object value) => value is ushort ? 1 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsUInt(object value) => value is uint ? 1 : 0;

    public static int RoundTripSByte(int x) => ReadSByte(unchecked((sbyte)x));
    public static int RoundTripByte(int x) => ReadByte(unchecked((byte)x));
    public static int RoundTripInt16(int x) => ReadInt16(unchecked((short)x));
    public static int RoundTripUInt16(int x) => ReadUInt16(unchecked((ushort)x));
    public static int RoundTripUInt(int x) => ReadUInt(unchecked((uint)x));

    public static int IdentifySByte(int x) => Identify(unchecked((sbyte)x));
    public static int IdentifyByte(int x) => Identify(unchecked((byte)x));
    public static int IdentifyInt16(int x) => Identify(unchecked((short)x));
    public static int IdentifyUInt16(int x) => Identify(unchecked((ushort)x));
    public static int IdentifyUInt(int x) => Identify(unchecked((uint)x));
}
