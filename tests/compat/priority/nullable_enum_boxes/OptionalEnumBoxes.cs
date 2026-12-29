using System;

internal enum Mode { Zero, Ready, Failed = -5, Edge = int.MinValue }
internal enum State { Zero, Ready, Failed = -5, Edge = int.MinValue }
internal enum SignedByte : sbyte { Zero, Low = -128, High = 127 }
internal enum UnsignedByte : byte { Zero, High = 255 }
internal enum SignedShort : short { Zero, Low = -32768, High = 32767 }
internal enum UnsignedShort : ushort { Zero, High = 65535 }
internal enum UnsignedWord : uint { Zero, High = uint.MaxValue }
internal enum SignedLong : long { Zero, Low = long.MinValue, High = long.MaxValue }
internal enum UnsignedLong : ulong { Zero, High = ulong.MaxValue }

public static class OptionalEnumBoxes
{
    private static object Box(Mode? item) => item;
    private static object Different(State? item) => item;
    private static Mode? Restore(object value) => (Mode?)value;
    private static State? Other(object value) => (State?)value;
    private static Mode? Cast(object value) => value as Mode?;
    private static bool Same(Mode? left, Mode? right) => left == right;
    private static bool Distinct(Mode? left, Mode? right) => left != right;
    private static long Pack(int x) => unchecked(((long)x << 32) | (uint)~x);

    private static object Carry(object value)
    {
        GC.Collect();
        return value;
    }

    public static int Lifted(int x)
    {
        Mode? value = (Mode)x;
        if (!Same(value, value) || Same(value, null) || !Same(null, null)) return 11;
        if (Distinct(value, value) || !Distinct(null, value) || Distinct(null, null)) return 13;
        return Distinct(value, (Mode)~x) ? x : 17;
    }

    public static int RoundTrip(int x)
    {
        object first = Box((Mode)x);
        Mode? restored = Restore(Carry(first));
        return (int)restored.Value;
    }

    public static int Empty(int x)
    {
        object value = Carry(Box(null));
        if (value != null || Restore(value).HasValue || Cast(value).HasValue) return 19;
        if (!object.Equals(value, null)) return 23;
        return (int)Restore(null).GetValueOrDefault((Mode)x);
    }

    public static int Zero(int x)
    {
        object value = Box(Mode.Zero);
        if (value == null || !Restore(value).HasValue || Restore(value).Value != Mode.Zero) return 29;
        return x;
    }

    public static int Exact(int x)
    {
        object item = Box((Mode)x);
        if (!(item is Mode) || item is State || item is int || item.GetType() != typeof(Mode)) return 31;
        return (int)(Mode)item;
    }

    public static int NullableTypeTest(int x)
    {
        object empty = Box(null);
        object zero = Box(Mode.Zero);
        object present = Box((Mode)x);
        object primitive = x;
        object plain = (Mode)x;
        if (empty is Mode? || empty is Mode || !(zero is Mode?) || !(present is Mode?)) return 33;
        if (present is State? || present is int? || primitive is Mode? || !(plain is Mode?)) return 35;
        SignedLong? wideEmpty = null;
        SignedLong? wideZero = SignedLong.Zero;
        object boxedWideEmpty = wideEmpty;
        object boxedWideZero = Carry(wideZero);
        if (boxedWideEmpty != null || boxedWideEmpty is SignedLong? || !(boxedWideZero is SignedLong?) ||
            boxedWideZero is long? || boxedWideZero is UnsignedLong?) return 36;
        return (int)Restore(present).Value;
    }

    public static int SafeCast(int x)
    {
        if (Cast(Different((State)x)).HasValue || Cast(x).HasValue || Cast(null).HasValue) return 37;
        object plain = (Mode)x;
        return (int)Cast(plain).Value;
    }

    public static int Mismatch(int x)
    {
        object value = Box((Mode)x);
        try { Other(value); return 117; }
        catch (InvalidCastException)
        {
            try { _ = (int?)value; return 119; }
            catch (InvalidCastException)
            {
                try { Restore(x); return 121; }
                catch (InvalidCastException) { return (int)Restore(value).Value; }
            }
        }
    }

    public static int NullUnbox(int x)
    {
        object empty = Box(null);
        int caught = 0;
        try { _ = (Mode)empty; return 127; }
        catch (NullReferenceException) { caught += 1; }
        try { _ = (Mode)(object)null; return 128; }
        catch (NullReferenceException) { caught += 2; }
        try { _ = (SignedLong)(object)null; return 129; }
        catch (NullReferenceException) { caught += 4; }
        try { _ = (SignedByte)(object)null; return 130; }
        catch (NullReferenceException) { caught += 8; }
        if (caught != 15 || Restore(empty).HasValue) return 131;
        return (int)Restore(Box((Mode)x)).Value;
    }

    public static int DirectUnboxRules(int x)
    {
        object boxedMode = Box((Mode)x);
        object boxedInt = x;
        object boxedState = Different((State)x);
        if ((Mode)boxedInt != (Mode)x || (int)boxedMode != x || (Mode)boxedState != (Mode)x) return 133;
        int caught = 0;
        try { _ = (uint)boxedMode; return 134; }
        catch (InvalidCastException) { caught += 1; }
        try { _ = (Mode)(object)unchecked((uint)x); return 135; }
        catch (InvalidCastException) { caught += 2; }
        try { _ = (Mode)(object)UnsignedWord.High; return 136; }
        catch (InvalidCastException) { caught += 4; }
        object boxedWide = (SignedLong?)(SignedLong)Pack(x);
        if ((long)boxedWide != Pack(x) || (long)(SignedLong)(object)Pack(x) != Pack(x)) return 137;
        try { _ = (SignedLong)(object)unchecked((ulong)Pack(x)); return 138; }
        catch (InvalidCastException) { caught += 8; }
        if (caught != 15) return 139;
        return (int)Restore(boxedMode).Value;
    }

    public static int Containers(int x)
    {
        Mode?[] values = new Mode?[2];
        values[1] = (Mode)x;
        object saved = Box(values[1]);
        values[1] = null;
        object[] items = new object[] { Box(values[0]), saved, Different((State)x) };
        GC.Collect();
        if (items[0] != null || Cast(items[2]).HasValue || values[1].HasValue) return 41;
        return (int)Restore(items[1]).Value;
    }

    public static int GarbageSweep(int x)
    {
        for (int i = 0; i < 4; i++)
        {
            object drop1 = Box((Mode)(x ^ i));
            object drop2 = (SignedLong?)(SignedLong)Pack(x ^ i);
            object drop3 = (SignedByte?)(SignedByte)unchecked((sbyte)(x + i));
            if (drop1 == null || drop2 == null || drop3 == null) return 42;
        }
        GC.Collect();
        object number = x;
        object other = Different((State)x);
        object kept = Box((Mode)x);
        GC.Collect();
        if (number is Mode || number is Mode? || !(number is int) || !(number is int?)) return 44;
        if (other is Mode || other is Mode? || !(other is State) || !(other is State?)) return 45;
        if (!(kept is Mode) || !(kept is Mode?) || kept.GetType() != typeof(Mode)) return 46;
        return (int)Restore(kept).Value;
    }

    public static int BoxedEquality(int x)
    {
        object left = Box((Mode)x);
        object equal = Box((Mode)x);
        object other = Different((State)x);
        if (ReferenceEquals(left, equal) || !ReferenceEquals(left, Carry(left))) return 43;
        if (!object.Equals(left, equal) || !left.Equals((Mode)x)) return 47;
        if (left.Equals(other) || left.Equals(x) || object.Equals(left, null)) return 53;
        return object.Equals(left, Box((Mode)~x)) ? 59 : x;
    }

    public static int InstanceEquality(int x)
    {
        Mode? value = (Mode)x;
        Mode? empty = null;
        if (!value.Equals(Box((Mode)x)) || value.Equals(Different((State)x)) ||
            value.Equals(null) || value.Equals(x) || value.Equals("Mode")) return 61;
        return empty.Equals(null) && !empty.Equals(value) ? x : 67;
    }

    public static int InstanceHash(int x)
    {
        Mode? value = (Mode)x;
        Mode? empty = null;
        SignedLong? wide = (SignedLong)Pack(x);
        SignedLong? wideEmpty = null;
        UnsignedByte? octet = (UnsignedByte)unchecked((byte)x);
        if (empty.GetHashCode() != 0 || wideEmpty.GetHashCode() != 0) return 69;
        return value.GetHashCode() ^ wide.GetHashCode() ^ octet.GetHashCode();
    }

    public static int GenericEquality(int x)
    {
        Mode? value = (Mode)x;
        Mode? other = (Mode)~x;
        if (!Nullable.Equals(value, value) || Nullable.Equals(value, other)) return 71;
        if (!Nullable.Equals<Mode>(null, null) || Nullable.Equals(value, null) || Nullable.Equals(null, value)) return 73;
        return Nullable.Equals(value, (Mode?)((Mode)x)) ? x : 75;
    }

    public static int WideEquality(int x)
    {
        SignedByte? sb = (SignedByte)unchecked((sbyte)x);
        SignedByte? sbOther = (SignedByte)unchecked((sbyte)~x);
        SignedLong? sl = (SignedLong)Pack(x);
        SignedLong? slOther = (SignedLong)~Pack(x);
        UnsignedLong? ul = (UnsignedLong)unchecked((ulong)Pack(x));
        if (!sb.Equals((SignedByte)unchecked((sbyte)x)) || sb.Equals(unchecked((sbyte)x)) || sb.Equals(null)) return 76;
        if (!sl.Equals((SignedLong)Pack(x)) || sl.Equals(Pack(x)) || sl.Equals(ul)) return 77;
        if (!Nullable.Equals(sb, sb) || Nullable.Equals(sb, sbOther) || !Nullable.Equals<SignedByte>(null, null)) return 78;
        if (!Nullable.Equals(sl, sl) || Nullable.Equals(sl, slOther) || Nullable.Equals(sl, null)) return 80;
        if (!Nullable.Equals(ul, ul) || Nullable.Equals(null, ul) || !Nullable.Equals<UnsignedLong>(null, null)) return 81;
        return Nullable.Equals(sl, (SignedLong?)(SignedLong)Pack(x)) ? x : 82;
    }

    public static int Wide(int x)
    {
        SignedLong? item = (SignedLong)Pack(x);
        object boxed = Carry(item);
        if (boxed is long || boxed is UnsignedLong || !(boxed is SignedLong)) return 79;
        if (boxed.GetType() != typeof(SignedLong) || !object.Equals(boxed, (SignedLong)Pack(x))) return 83;
        if ((boxed as UnsignedLong?).HasValue || (boxed as long?).HasValue) return 89;
        if ((long)(SignedLong)boxed != Pack(x)) return 97;
        SignedLong? restored = (SignedLong?)boxed;
        return (long)restored.Value == Pack(x) ? x : 101;
    }

    public static int WideMismatch(int x)
    {
        UnsignedLong? value = (UnsignedLong)unchecked((ulong)Pack(x));
        object item = Carry(value);
        try { _ = (ulong?)item; return 123; }
        catch (InvalidCastException)
        {
            try { _ = (SignedLong?)item; return 125; }
            catch (InvalidCastException)
            {
                UnsignedLong? copy = item as UnsignedLong?;
                return copy == value ? x : 103;
            }
        }
    }

    public static int SignedByteSlot(int x)
    {
        SignedByte? value = (SignedByte)unchecked((sbyte)x);
        object item = Carry(value);
        if (!(item is SignedByte) || item is sbyte || item.GetType() != typeof(SignedByte)) return 107;
        if (!item.Equals((SignedByte)unchecked((sbyte)x)) || item.Equals(unchecked((sbyte)x))) return 109;
        if ((item as sbyte?).HasValue || (item as SignedByte?) != value) return 113;
        return unchecked((int)((SignedByte?)item).Value);
    }

    public static int UnsignedByteSlot(int x)
    {
        UnsignedByte? value = (UnsignedByte)unchecked((byte)x);
        object item = Carry(value);
        if (!(item is UnsignedByte) || item is byte || item.GetType() != typeof(UnsignedByte)) return 107;
        if (!item.Equals((UnsignedByte)unchecked((byte)x)) || item.Equals(unchecked((byte)x))) return 109;
        if ((item as byte?).HasValue || (item as UnsignedByte?) != value) return 113;
        return unchecked((int)((UnsignedByte?)item).Value);
    }

    public static int SignedShortSlot(int x)
    {
        SignedShort? value = (SignedShort)unchecked((short)x);
        object item = Carry(value);
        if (!(item is SignedShort) || item is short || item.GetType() != typeof(SignedShort)) return 107;
        if (!item.Equals((SignedShort)unchecked((short)x)) || item.Equals(unchecked((short)x))) return 109;
        if ((item as short?).HasValue || (item as SignedShort?) != value) return 113;
        return unchecked((int)((SignedShort?)item).Value);
    }

    public static int UnsignedShortSlot(int x)
    {
        UnsignedShort? value = (UnsignedShort)unchecked((ushort)x);
        object item = Carry(value);
        if (!(item is UnsignedShort) || item is ushort || item.GetType() != typeof(UnsignedShort)) return 107;
        if (!item.Equals((UnsignedShort)unchecked((ushort)x)) || item.Equals(unchecked((ushort)x))) return 109;
        if ((item as ushort?).HasValue || (item as UnsignedShort?) != value) return 113;
        return unchecked((int)((UnsignedShort?)item).Value);
    }

    public static int UnsignedWordSlot(int x)
    {
        UnsignedWord? value = (UnsignedWord)unchecked((uint)x);
        object item = Carry(value);
        if (!(item is UnsignedWord) || item is uint || item.GetType() != typeof(UnsignedWord)) return 107;
        if (!item.Equals((UnsignedWord)unchecked((uint)x)) || item.Equals(unchecked((uint)x))) return 109;
        if ((item as uint?).HasValue || (item as UnsignedWord?) != value) return 113;
        return unchecked((int)((UnsignedWord?)item).Value);
    }
}
