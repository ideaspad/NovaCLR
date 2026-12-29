using System;

public enum TinySByte : sbyte
{
    Max = 127,
    Zero = 0,
    NegOne = -1,
    Min = -128,
    One = 1,
}

[Flags]
public enum ByteFlags : byte
{
    High = 128,
    None = 0,
    Read = 1,
    Write = 2,
    Exec = 4,
    All = 7,
}

public enum ShortKind : short
{
    Max = 32767,
    Neg = -5,
    Zero = 0,
    One = 1,
    Min = -32768,
}

[Flags]
public enum UShortMask : ushort
{
    Top = 0x8000,
    Zero = 0,
    A = 1,
    B = 2,
}

[Flags]
public enum IntPerm : int
{
    None = 0,
    Alpha = 1,
    Beta = 2,
    Gamma = 4,
    Mixed = 3,
    Neg = -1,
    Café = 8,
    Ωmega = 16,
    Žeta = 32,
}

public enum UIntCode : uint
{
    Max = uint.MaxValue,
    Zero = 0,
    One = 1,
    High = 0x80000001u,
}

public enum OtherUInt : uint
{
    Zero = 0,
    One = 1,
}

public enum LongSpan : long
{
    Max = long.MaxValue,
    Min = long.MinValue,
    Zero = 0,
    Neg = -42,
    Big = 0x100000001L,
}

[Flags]
public enum ULongBits : ulong
{
    High = 0x8000000000000000UL,
    Zero = 0,
    Low = 1,
    Mid = 0x100000000000UL,
}

public static class Entry
{
    private static int Mix(int h, int v) => unchecked((h * 31) ^ v);

    private static int HashStr(string? s)
    {
        if (s is null) return -1;
        int h = s.Length;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    public static int ParseGenericWidths(int a)
    {
        int h = a;
        h = Mix(h, (int)Enum.Parse<TinySByte>("Min"));
        h = Mix(h, (int)Enum.Parse<TinySByte>("-128"));
        h = Mix(h, (int)Enum.Parse<TinySByte>("max", true));
        h = Mix(h, (int)Enum.Parse<TinySByte>("  127 \0".AsSpan()));
        h = Mix(h, (int)Enum.Parse<TinySByte>("negone".AsSpan(), true));

        h = Mix(h, (int)Enum.Parse<ByteFlags>("Read, Exec"));
        h = Mix(h, (int)Enum.Parse<ByteFlags>("\u2003read , \u00A0high\t", true));
        h = Mix(h, (int)Enum.Parse<ByteFlags>("Read, Write, High".AsSpan()));
        h = Mix(h, (int)Enum.Parse<ByteFlags>("  exec , write ".AsSpan(), true));
        h = Mix(h, (int)Enum.Parse<ByteFlags>("+131"));

        h = Mix(h, (int)Enum.Parse<ShortKind>("Min"));
        h = Mix(h, (int)Enum.Parse<ShortKind>("-32768".AsSpan()));
        h = Mix(h, (int)Enum.Parse<ShortKind>("neg", true));

        h = Mix(h, (int)Enum.Parse<UShortMask>("A, Top"));
        h = Mix(h, (int)Enum.Parse<UShortMask>("b , top".AsSpan(), true));
        h = Mix(h, (int)Enum.Parse<UShortMask>("65535"));

        h = Mix(h, (int)Enum.Parse<IntPerm>("Alpha, Gamma"));
        h = Mix(h, (int)Enum.Parse<IntPerm>("café, ωmega, žeta", true));
        h = Mix(h, (int)Enum.Parse<IntPerm>("CAFÉ , ΩMEGA , ŽETA".AsSpan(), true));
        h = Mix(h, (int)Enum.Parse<IntPerm>("-1"));

        h = Mix(h, unchecked((int)Enum.Parse<UIntCode>("High")));
        h = Mix(h, unchecked((int)Enum.Parse<UIntCode>("4294967295".AsSpan())));
        h = Mix(h, unchecked((int)Enum.Parse<UIntCode>("max", true)));

        long l1 = (long)Enum.Parse<LongSpan>("Min");
        long l2 = (long)Enum.Parse<LongSpan>("Big");
        long l3 = (long)Enum.Parse<LongSpan>("-42".AsSpan());
        long l4 = (long)Enum.Parse<LongSpan>("max", true);
        h = Mix(h, unchecked((int)(l1 ^ (l1 >> 32))));
        h = Mix(h, unchecked((int)(l2 ^ (l2 >> 32))));
        h = Mix(h, unchecked((int)(l3 ^ (l3 >> 32))));
        h = Mix(h, unchecked((int)(l4 ^ (l4 >> 32))));

        ulong u1 = (ulong)Enum.Parse<ULongBits>("Low, Mid, High");
        ulong u2 = (ulong)Enum.Parse<ULongBits>("high , low".AsSpan(), true);
        ulong u3 = (ulong)Enum.Parse<ULongBits>("18446744073709551615");
        h = Mix(h, unchecked((int)(u1 ^ (u1 >> 32))));
        h = Mix(h, unchecked((int)(u2 ^ (u2 >> 32))));
        h = Mix(h, unchecked((int)(u3 ^ (u3 >> 32))));
        return h;
    }

    public static int TryParseGenericWidths(int a)
    {
        int h = a;
        if (Enum.TryParse<TinySByte>("NegOne", out TinySByte sb1)) h = Mix(h, (int)sb1);
        TinySByte sb2 = TinySByte.Max;
        if (!Enum.TryParse<TinySByte>("128", out sb2)) h = Mix(h, 100 + (int)sb2);
        if (!Enum.TryParse<TinySByte>("negone", false, out sb2)) h = Mix(h, 200 + (int)sb2);
        if (Enum.TryParse<TinySByte>("negone".AsSpan(), true, out sb2)) h = Mix(h, 300 + (int)sb2);
        if (!Enum.TryParse<TinySByte>((string?)null, out sb2)) h = Mix(h, 400 + (int)sb2);
        if (!Enum.TryParse<TinySByte>("   ".AsSpan(), out sb2)) h = Mix(h, 500 + (int)sb2);

        if (Enum.TryParse<ByteFlags>("Read, Write", out ByteFlags bf1)) h = Mix(h, (int)bf1);
        ByteFlags bf2 = ByteFlags.High;
        if (!Enum.TryParse<ByteFlags>("-1", out bf2)) h = Mix(h, 600 + (int)bf2);
        if (!Enum.TryParse<ByteFlags>("Read,".AsSpan(), out bf2)) h = Mix(h, 700 + (int)bf2);
        if (Enum.TryParse<ByteFlags>("all".AsSpan(), true, out bf2)) h = Mix(h, 800 + (int)bf2);

        if (Enum.TryParse<ShortKind>("-32768", out ShortKind sk1)) h = Mix(h, (int)sk1);
        if (!Enum.TryParse<ShortKind>("32768", out ShortKind sk2)) h = Mix(h, 900 + (int)sk2);

        if (Enum.TryParse<UShortMask>("A, B, Top".AsSpan(), out UShortMask us1)) h = Mix(h, (int)us1);
        if (!Enum.TryParse<UShortMask>("65536", out UShortMask us2)) h = Mix(h, 1000 + (int)us2);

        if (Enum.TryParse<IntPerm>("café, žeta", true, out IntPerm ip1)) h = Mix(h, (int)ip1);
        if (!Enum.TryParse<IntPerm>("café", false, out IntPerm ip2)) h = Mix(h, 1100 + (int)ip2);
        if (!Enum.TryParse<IntPerm>("2147483648", out ip2)) h = Mix(h, 1200 + (int)ip2);

        if (Enum.TryParse<UIntCode>("High".AsSpan(), out UIntCode ui1)) h = Mix(h, unchecked((int)ui1));
        if (!Enum.TryParse<UIntCode>("-1", out UIntCode ui2)) h = Mix(h, 1300 + unchecked((int)ui2));

        if (Enum.TryParse<LongSpan>("Big", out LongSpan ls1))
            h = Mix(h, unchecked((int)((long)ls1 ^ ((long)ls1 >> 32))));
        LongSpan ls2 = LongSpan.Max;
        if (!Enum.TryParse<LongSpan>("9223372036854775808".AsSpan(), out ls2))
            h = Mix(h, 1400 + unchecked((int)(long)ls2));

        if (Enum.TryParse<ULongBits>("Mid, High", true, out ULongBits ul1))
            h = Mix(h, unchecked((int)((ulong)ul1 ^ ((ulong)ul1 >> 32))));
        ULongBits ul2 = ULongBits.High;
        if (!Enum.TryParse<ULongBits>("18446744073709551616", out ul2))
            h = Mix(h, 1500 + unchecked((int)(ulong)ul2));
        return h;
    }

    public static int ParseTypeWidths(int a)
    {
        int h = a;
        object o1 = Enum.Parse(typeof(TinySByte), "Min");
        h = Mix(h, (o1 is TinySByte ? 1 : 0) + (o1 is sbyte ? 10 : 0) + (int)(TinySByte)o1);

        object o2 = Enum.Parse(typeof(ByteFlags), "read, high", true);
        h = Mix(h, (o2 is ByteFlags ? 1 : 0) + (o2 is byte ? 10 : 0) + (int)(ByteFlags)o2);

        object o3 = Enum.Parse(typeof(ShortKind), "-5".AsSpan());
        h = Mix(h, (o3 is ShortKind ? 1 : 0) + (int)(ShortKind)o3);

        object o4 = Enum.Parse(typeof(UShortMask), "a, top".AsSpan(), true);
        h = Mix(h, (o4 is UShortMask ? 1 : 0) + (int)(UShortMask)o4);

        object o5 = Enum.Parse(typeof(IntPerm), "ωmega, café", true);
        h = Mix(h, (o5 is IntPerm ? 1 : 0) + (int)(IntPerm)o5);

        object o6 = Enum.Parse(typeof(UIntCode), "High".AsSpan());
        h = Mix(h, (o6 is UIntCode ? 1 : 0) + unchecked((int)(UIntCode)o6));

        object o7 = Enum.Parse(typeof(LongSpan), "Min");
        long lv = (long)(LongSpan)o7;
        h = Mix(h, (o7 is LongSpan ? 1 : 0) + unchecked((int)(lv ^ (lv >> 32))));

        object o8 = Enum.Parse(typeof(ULongBits), "low, high".AsSpan(), true);
        ulong uv = (ulong)(ULongBits)o8;
        h = Mix(h, (o8 is ULongBits ? 1 : 0) + unchecked((int)(uv ^ (uv >> 32))));
        return h;
    }

    public static int TryParseTypeWidths(int a)
    {
        int h = a;
        if (Enum.TryParse(typeof(TinySByte), "Max", out object? r1) && r1 is TinySByte v1) h = Mix(h, (int)v1);
        object? fail1 = new object();
        if (!Enum.TryParse(typeof(TinySByte), "Nope", out fail1) && fail1 is null) h = Mix(h, 11);

        if (Enum.TryParse(typeof(ByteFlags), "exec, read", true, out object? r2) && r2 is ByteFlags v2) h = Mix(h, (int)v2);
        if (!Enum.TryParse(typeof(ByteFlags), "exec", false, out object? fail2) && fail2 is null) h = Mix(h, 22);

        if (Enum.TryParse(typeof(ShortKind), "Min".AsSpan(), out object? r3) && r3 is ShortKind v3) h = Mix(h, (int)v3);
        if (Enum.TryParse(typeof(UShortMask), "b, top".AsSpan(), true, out object? r4) && r4 is UShortMask v4) h = Mix(h, (int)v4);
        if (Enum.TryParse(typeof(IntPerm), "Café, Beta", out object? r5) && r5 is IntPerm v5) h = Mix(h, (int)v5);
        if (Enum.TryParse(typeof(UIntCode), "4294967295".AsSpan(), out object? r6) && r6 is UIntCode v6) h = Mix(h, unchecked((int)v6));
        if (Enum.TryParse(typeof(LongSpan), "big".AsSpan(), true, out object? r7) && r7 is LongSpan v7)
            h = Mix(h, unchecked((int)((long)v7 ^ ((long)v7 >> 32))));
        if (Enum.TryParse(typeof(ULongBits), "High", out object? r8) && r8 is ULongBits v8)
            h = Mix(h, unchecked((int)((ulong)v8 ^ ((ulong)v8 >> 32))));
        if (!Enum.TryParse(typeof(ULongBits), "-1".AsSpan(), true, out object? fail8) && fail8 is null) h = Mix(h, 88);
        return h;
    }

    public static int IsDefinedAll(int a)
    {
        int h = a;
        h = Mix(h, Enum.IsDefined<TinySByte>(TinySByte.Min) ? 1 : 0);
        h = Mix(h, Enum.IsDefined<TinySByte>((TinySByte)42) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(TinySByte), (sbyte)-128) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(TinySByte), "NegOne") ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(TinySByte), "negone") ? 1 : 0);

        h = Mix(h, Enum.IsDefined<ByteFlags>(ByteFlags.High) ? 1 : 0);
        h = Mix(h, Enum.IsDefined<ByteFlags>((ByteFlags)99) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(ByteFlags), (byte)7) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(ByteFlags), ByteFlags.Exec) ? 1 : 0);

        h = Mix(h, Enum.IsDefined<ShortKind>(ShortKind.Neg) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(ShortKind), (short)-32768) ? 1 : 0);
        h = Mix(h, Enum.IsDefined<UShortMask>(UShortMask.Top) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(UShortMask), (ushort)0x8000) ? 1 : 0);
        h = Mix(h, Enum.IsDefined<IntPerm>(IntPerm.Café) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(IntPerm), "Ωmega") ? 1 : 0);
        h = Mix(h, Enum.IsDefined<UIntCode>(UIntCode.High) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(UIntCode), 0x80000001u) ? 1 : 0);
        h = Mix(h, Enum.IsDefined<LongSpan>(LongSpan.Big) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(LongSpan), long.MinValue) ? 1 : 0);
        h = Mix(h, Enum.IsDefined<ULongBits>(ULongBits.High) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(ULongBits), 0x8000000000000000UL) ? 1 : 0);
        h = Mix(h, Enum.IsDefined(typeof(ULongBits), 999UL) ? 1 : 0);

        try { Enum.IsDefined(typeof(UIntCode), OtherUInt.One); h = Mix(h, -1); }
        catch (ArgumentException) { h = Mix(h, 71); }
        try { Enum.IsDefined(typeof(ByteFlags), (int)1); h = Mix(h, -2); }
        catch (ArgumentException) { h = Mix(h, 72); }
        try { Enum.IsDefined(typeof(ByteFlags), true); h = Mix(h, -3); }
        catch (InvalidOperationException) { h = Mix(h, 73); }
        try { Enum.IsDefined(typeof(int), 1); h = Mix(h, -4); }
        catch (ArgumentException) { h = Mix(h, 74); }
        try { Enum.IsDefined(typeof(ByteFlags), null!); h = Mix(h, -5); }
        catch (ArgumentNullException) { h = Mix(h, 75); }
        return h;
    }

    public static int GetNameAll(int a)
    {
        int h = a;
        h = Mix(h, HashStr(Enum.GetName<TinySByte>(TinySByte.Min)));
        h = Mix(h, HashStr(Enum.GetName<TinySByte>((TinySByte)55)));
        h = Mix(h, HashStr(Enum.GetName(typeof(TinySByte), (sbyte)-1)));
        h = Mix(h, HashStr(Enum.GetName<ByteFlags>(ByteFlags.High)));
        h = Mix(h, HashStr(Enum.GetName(typeof(ByteFlags), (byte)4)));
        h = Mix(h, HashStr(Enum.GetName<ShortKind>(ShortKind.Neg)));
        h = Mix(h, HashStr(Enum.GetName(typeof(ShortKind), (short)32767)));
        h = Mix(h, HashStr(Enum.GetName<UShortMask>(UShortMask.Top)));
        h = Mix(h, HashStr(Enum.GetName(typeof(UShortMask), (ushort)2)));
        string? cafe1 = Enum.GetName<IntPerm>(IntPerm.Café);
        string? cafe2 = Enum.GetName(typeof(IntPerm), IntPerm.Café);
        h = Mix(h, HashStr(cafe1));
        h = Mix(h, ReferenceEquals(cafe1, cafe2) ? 1 : 0);
        h = Mix(h, HashStr(Enum.GetName<UIntCode>(UIntCode.High)));
        h = Mix(h, HashStr(Enum.GetName(typeof(UIntCode), uint.MaxValue)));
        h = Mix(h, HashStr(Enum.GetName<LongSpan>(LongSpan.Min)));
        h = Mix(h, HashStr(Enum.GetName(typeof(LongSpan), 0x100000001L)));
        h = Mix(h, HashStr(Enum.GetName<ULongBits>(ULongBits.High)));
        h = Mix(h, HashStr(Enum.GetName(typeof(ULongBits), 0x100000000000UL)));
        h = Mix(h, HashStr(Enum.GetName(typeof(ULongBits), 77UL)));

        try { Enum.GetName(typeof(ByteFlags), null!); h = Mix(h, -1); }
        catch (ArgumentNullException) { h = Mix(h, 81); }
        try { Enum.GetName(typeof(string), 0); h = Mix(h, -2); }
        catch (ArgumentException) { h = Mix(h, 82); }
        try { Enum.GetName(typeof(ByteFlags), "Read"); h = Mix(h, -3); }
        catch (ArgumentException) { h = Mix(h, 83); }
        return h;
    }

    public static int GetNamesAll(int a)
    {
        int h = a;
        int Scan(string[] arr)
        {
            int x = arr.Length;
            for (int i = 0; i < arr.Length; i++) x = Mix(x, HashStr(arr[i]));
            return x;
        }
        string[] n1 = Enum.GetNames<TinySByte>();
        string[] n2 = Enum.GetNames(typeof(TinySByte));
        h = Mix(h, Scan(n1));
        h = Mix(h, !ReferenceEquals(n1, n2) ? 1 : 0);
        h = Mix(h, ReferenceEquals(n1[0], n2[0]) ? 1 : 0);

        h = Mix(h, Scan(Enum.GetNames<ByteFlags>()));
        h = Mix(h, Scan(Enum.GetNames(typeof(ByteFlags))));
        h = Mix(h, Scan(Enum.GetNames<ShortKind>()));
        h = Mix(h, Scan(Enum.GetNames<UShortMask>()));
        h = Mix(h, Scan(Enum.GetNames<IntPerm>()));
        h = Mix(h, Scan(Enum.GetNames<UIntCode>()));
        h = Mix(h, Scan(Enum.GetNames<LongSpan>()));
        h = Mix(h, Scan(Enum.GetNames<ULongBits>()));
        h = Mix(h, Scan(Enum.GetNames(typeof(ULongBits))));
        return h;
    }

    public static int GetValuesAll(int a)
    {
        int h = a;
        TinySByte[] v1 = Enum.GetValues<TinySByte>();
        Array a1 = Enum.GetValues(typeof(TinySByte));
        h = Mix(h, v1.Length * 17 + a1.Length);
        for (int i = 0; i < v1.Length; i++) h = Mix(h, (int)v1[i]);
        object? box1 = a1.GetValue(0);
        h = Mix(h, (box1 is TinySByte ? 1 : 0) + (int)(TinySByte)box1!);
        TinySByte[] cast1 = (TinySByte[])a1;
        h = Mix(h, cast1.Length + (int)cast1[cast1.Length - 1]);

        ByteFlags[] v2 = Enum.GetValues<ByteFlags>();
        Array a2 = Enum.GetValues(typeof(ByteFlags));
        for (int i = 0; i < v2.Length; i++) h = Mix(h, (int)v2[i]);
        object? box2 = a2.GetValue(a2.Length - 1);
        h = Mix(h, (box2 is ByteFlags ? 1 : 0) + (int)(ByteFlags)box2!);
        ByteFlags[] cast2 = (ByteFlags[])a2;
        h = Mix(h, (int)cast2[0] + (int)cast2[cast2.Length - 1]);

        ShortKind[] v3 = Enum.GetValues<ShortKind>();
        for (int i = 0; i < v3.Length; i++) h = Mix(h, (int)v3[i]);
        UShortMask[] v4 = Enum.GetValues<UShortMask>();
        for (int i = 0; i < v4.Length; i++) h = Mix(h, (int)v4[i]);
        IntPerm[] v5 = Enum.GetValues<IntPerm>();
        for (int i = 0; i < v5.Length; i++) h = Mix(h, (int)v5[i]);
        UIntCode[] v6 = Enum.GetValues<UIntCode>();
        for (int i = 0; i < v6.Length; i++) h = Mix(h, unchecked((int)v6[i]));
        LongSpan[] v7 = Enum.GetValues<LongSpan>();
        for (int i = 0; i < v7.Length; i++)
            h = Mix(h, unchecked((int)((long)v7[i] ^ ((long)v7[i] >> 32))));

        ULongBits[] v8 = Enum.GetValues<ULongBits>();
        Array a8 = Enum.GetValues(typeof(ULongBits));
        for (int i = 0; i < v8.Length; i++)
            h = Mix(h, unchecked((int)((ulong)v8[i] ^ ((ulong)v8[i] >> 32))));
        object? box8 = a8.GetValue(a8.Length - 1);
        ulong uv8 = (ulong)(ULongBits)box8!;
        h = Mix(h, (box8 is ULongBits ? 1 : 0) + unchecked((int)(uv8 ^ (uv8 >> 32))));
        ULongBits[] cast8 = (ULongBits[])a8;
        h = Mix(h, cast8.Length);
        return h;
    }

    public static int GetValuesUnderlyingAll(int a)
    {
        int h = a;
        sbyte[] u1 = (sbyte[])Enum.GetValuesAsUnderlyingType<TinySByte>();
        for (int i = 0; i < u1.Length; i++) h = Mix(h, u1[i]);

        Array raw2 = Enum.GetValuesAsUnderlyingType(typeof(ByteFlags));
        object? b2 = raw2.GetValue(raw2.Length - 1);
        h = Mix(h, (b2 is byte ? 1 : 0) + (b2 is ByteFlags ? 10 : 0) + (byte)b2!);
        byte[] u2 = (byte[])raw2;
        for (int i = 0; i < u2.Length; i++) h = Mix(h, u2[i]);

        short[] u3 = (short[])Enum.GetValuesAsUnderlyingType<ShortKind>();
        for (int i = 0; i < u3.Length; i++) h = Mix(h, u3[i]);

        ushort[] u4 = (ushort[])Enum.GetValuesAsUnderlyingType(typeof(UShortMask));
        for (int i = 0; i < u4.Length; i++) h = Mix(h, u4[i]);

        int[] u5 = (int[])Enum.GetValuesAsUnderlyingType<IntPerm>();
        for (int i = 0; i < u5.Length; i++) h = Mix(h, u5[i]);

        uint[] u6 = (uint[])Enum.GetValuesAsUnderlyingType(typeof(UIntCode));
        for (int i = 0; i < u6.Length; i++) h = Mix(h, unchecked((int)u6[i]));

        long[] u7 = (long[])Enum.GetValuesAsUnderlyingType<LongSpan>();
        for (int i = 0; i < u7.Length; i++) h = Mix(h, unchecked((int)(u7[i] ^ (u7[i] >> 32))));

        Array raw8 = Enum.GetValuesAsUnderlyingType(typeof(ULongBits));
        object? b8 = raw8.GetValue(raw8.Length - 1);
        ulong v8 = (ulong)b8!;
        h = Mix(h, (b8 is ulong ? 1 : 0) + (b8 is ULongBits ? 10 : 0) + unchecked((int)(v8 ^ (v8 >> 32))));
        ulong[] u8 = (ulong[])raw8;
        h = Mix(h, u8.Length);
        return h;
    }

    public static int GetUnderlyingTypeAll(int a)
    {
        int h = a;
        h = Mix(h, Enum.GetUnderlyingType(typeof(TinySByte)) == typeof(sbyte) ? 1 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(ByteFlags)) == typeof(byte) ? 2 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(ShortKind)) == typeof(short) ? 3 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(UShortMask)) == typeof(ushort) ? 4 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(IntPerm)) == typeof(int) ? 5 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(UIntCode)) == typeof(uint) ? 6 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(LongSpan)) == typeof(long) ? 7 : 0);
        h = Mix(h, Enum.GetUnderlyingType(typeof(ULongBits)) == typeof(ulong) ? 8 : 0);
        try { Enum.GetUnderlyingType(null!); h = Mix(h, -1); }
        catch (ArgumentNullException) { h = Mix(h, 91); }
        try { Enum.GetUnderlyingType(typeof(int)); h = Mix(h, -2); }
        catch (ArgumentException) { h = Mix(h, 92); }
        return h;
    }

    public static int HasFlagAll(int a)
    {
        int h = a;
        h = Mix(h, TinySByte.NegOne.HasFlag(TinySByte.One) ? 1 : 0);
        h = Mix(h, TinySByte.One.HasFlag(TinySByte.Zero) ? 1 : 0);
        h = Mix(h, TinySByte.One.HasFlag(TinySByte.NegOne) ? 1 : 0);

        ByteFlags bf = ByteFlags.Read | ByteFlags.High;
        h = Mix(h, bf.HasFlag(ByteFlags.Read) ? 1 : 0);
        h = Mix(h, bf.HasFlag(ByteFlags.High) ? 1 : 0);
        h = Mix(h, bf.HasFlag(ByteFlags.Write) ? 1 : 0);
        h = Mix(h, bf.HasFlag(ByteFlags.None) ? 1 : 0);

        h = Mix(h, ShortKind.Min.HasFlag(ShortKind.Min) ? 1 : 0);
        h = Mix(h, (UShortMask.A | UShortMask.Top).HasFlag(UShortMask.Top) ? 1 : 0);
        h = Mix(h, (IntPerm.Alpha | IntPerm.Café).HasFlag(IntPerm.Café) ? 1 : 0);
        h = Mix(h, UIntCode.High.HasFlag(UIntCode.One) ? 1 : 0);
        h = Mix(h, LongSpan.Big.HasFlag(LongSpan.Big) ? 1 : 0);
        ULongBits ul = ULongBits.Low | ULongBits.High;
        h = Mix(h, ul.HasFlag(ULongBits.High) ? 1 : 0);
        h = Mix(h, ul.HasFlag(ULongBits.Mid) ? 1 : 0);

        Enum eu = UIntCode.One;
        try { eu.HasFlag(null!); h = Mix(h, -1); }
        catch (ArgumentNullException) { h = Mix(h, 61); }
        try { eu.HasFlag(OtherUInt.One); h = Mix(h, -2); }
        catch (ArgumentException) { h = Mix(h, 62); }
        return h;
    }

    public static int ExceptionsAndRecovery(int a)
    {
        int h = a;
        try { Enum.Parse<TinySByte>((string)null!); h = Mix(h, -1); }
        catch (ArgumentNullException) { h = Mix(h, 1); }

        try { Enum.Parse<TinySByte>(""); h = Mix(h, -2); }
        catch (ArgumentException) { h = Mix(h, 2); }

        try { Enum.Parse<ByteFlags>("   ".AsSpan()); h = Mix(h, -3); }
        catch (ArgumentException) { h = Mix(h, 3); }

        try { Enum.Parse<ByteFlags>("Unknown"); h = Mix(h, -4); }
        catch (ArgumentException) { h = Mix(h, 4); }

        try { Enum.Parse<ByteFlags>("read", false); h = Mix(h, -5); }
        catch (ArgumentException) { h = Mix(h, 5); }

        try { Enum.Parse<TinySByte>("128"); h = Mix(h, -6); }
        catch (OverflowException) { h = Mix(h, 6); }

        try { Enum.Parse<ByteFlags>("256"); h = Mix(h, -7); }
        catch (OverflowException) { h = Mix(h, 7); }

        try { Enum.Parse<ByteFlags>("-1"); h = Mix(h, -8); }
        catch (OverflowException) { h = Mix(h, 8); }

        try { Enum.Parse<ShortKind>("32768"); h = Mix(h, -9); }
        catch (OverflowException) { h = Mix(h, 9); }

        try { Enum.Parse<UShortMask>("65536"); h = Mix(h, -10); }
        catch (OverflowException) { h = Mix(h, 10); }

        try { Enum.Parse<IntPerm>("2147483648"); h = Mix(h, -11); }
        catch (OverflowException) { h = Mix(h, 11); }

        try { Enum.Parse<UIntCode>("4294967296"); h = Mix(h, -12); }
        catch (OverflowException) { h = Mix(h, 12); }

        try { Enum.Parse<LongSpan>("9223372036854775808"); h = Mix(h, -13); }
        catch (OverflowException) { h = Mix(h, 13); }

        try { Enum.Parse<ULongBits>("18446744073709551616"); h = Mix(h, -14); }
        catch (OverflowException) { h = Mix(h, 14); }

        try { Enum.Parse(null!, "None"); h = Mix(h, -15); }
        catch (ArgumentNullException) { h = Mix(h, 15); }

        try { Enum.Parse(typeof(int), "1"); h = Mix(h, -16); }
        catch (ArgumentException) { h = Mix(h, 16); }

        // Same-context recovery immediately after caught exceptions.
        h = Mix(h, (int)Enum.Parse<ByteFlags>("Read, High"));
        h = Mix(h, Enum.TryParse<ULongBits>("Mid, High", out ULongBits recovered)
            ? unchecked((int)((ulong)recovered ^ ((ulong)recovered >> 32))) : -99);
        h = Mix(h, HashStr(Enum.GetName<IntPerm>(IntPerm.Ωmega)));
        return h;
    }

    public static int GcRootingAndCache(int a)
    {
        int h = a;
        string[] namesBefore = Enum.GetNames<ByteFlags>();
        ByteFlags[] valsBefore = Enum.GetValues<ByteFlags>();
        object boxedBefore = Enum.Parse(typeof(ULongBits), "Low, High");
        Array underBefore = Enum.GetValuesAsUnderlyingType(typeof(LongSpan));
        string? nameBefore = Enum.GetName<IntPerm>(IntPerm.Café);

        GC.Collect();

        // Held references must survive GC intact.
        h = Mix(h, namesBefore.Length + valsBefore.Length + underBefore.Length);
        h = Mix(h, HashStr(namesBefore[namesBefore.Length - 1]));
        h = Mix(h, (int)valsBefore[valsBefore.Length - 1]);
        ulong bv = (ulong)(ULongBits)boxedBefore;
        h = Mix(h, unchecked((int)(bv ^ (bv >> 32))));
        h = Mix(h, HashStr(nameBefore));

        // Weak RuntimeTypeCache repopulation after GC.Collect must succeed identically.
        string[] namesAfter = Enum.GetNames<ByteFlags>();
        h = Mix(h, namesAfter.Length);
        h = Mix(h, HashStr(namesAfter[namesAfter.Length - 1]));
        h = Mix(h, (int)Enum.Parse<ByteFlags>("write, high", true));
        h = Mix(h, Enum.IsDefined<ULongBits>(ULongBits.High) ? 1 : 0);
        return h;
    }
}
