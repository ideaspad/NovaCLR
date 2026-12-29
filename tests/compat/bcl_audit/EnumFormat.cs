#nullable disable
#pragma warning disable CS0618
using System;
using System.Globalization;

internal sealed class TagAttribute : Attribute { }
internal sealed class Marker { }

public enum SignedByte : sbyte { Min = sbyte.MinValue, Neg = -5, Zero = 0, One = 1, Max = sbyte.MaxValue }
public enum ByteCode : byte { Zero = 0, One = 1, Two = 2, Three = 3 }
[Obsolete("plain")]
[Tag]
public enum SignedShort : short { High = 300, Neg = -42, Min = short.MinValue, Zero = 0, DupA = 5, DupB = 5 }
public enum Word : ushort { Zero = 0, Ten = 10, Mid = 1000, Max = ushort.MaxValue }
public enum SignedInt : int { Min = int.MinValue, Zero = 0, One = 1, Two = 2, Max = int.MaxValue }
public enum Word32 : uint { Alpha = 7, Beta = 42, Gamma = 0x80000001u, Max = uint.MaxValue }
public enum SignedLong : long { Zero = 0, Big = 0x123456789abcdef0L, Min = long.MinValue, Neg = -7, Max = long.MaxValue }
public enum Word64 : ulong { Zero = 0, One = 1, High = 0x8000000000000001UL, Max = ulong.MaxValue }

[Flags]
public enum FlagsByte : byte { None = 0, A = 1, B = 2, C = 4, AB = 3, High = 0x80 }

[Flags]
public enum FlagsSByte : sbyte { Bit0 = 1, Bit1 = 2, Bit2 = 4, Neg = -128 }

[Flags]
[Obsolete("flags")]
[Tag]
public enum FlagsUnicode : ushort { None = 0, 日本語 = 1, Ελληνικά = 2, ÄÖÜ = 4, High = 0x8000 }

[Flags]
public enum FlagsInt : int { All = -1, Write = 2, None = 0, Read = 1, Execute = 4, Both = 3 }

[Flags]
public enum FlagsULong : ulong { None = 0, Low = 1, Mid = 1UL << 31, High = 1UL << 63, All = ulong.MaxValue }

public enum EmptyByte : byte { }
public enum EmptyLong : long { }

public enum LargeUShort : ushort
{
    V39 = 390, V12 = 120, V00 = 0, V25 = 250, V07 = 70, V33 = 330, V18 = 180, V04 = 40,
    V29 = 290, V11 = 110, V02 = 20, V36 = 360, V15 = 150, V22 = 220, V09 = 90, V31 = 310,
    V05 = 50, V27 = 270, V14 = 140, V38 = 380, V01 = 10, V20 = 200, V34 = 340, V08 = 80,
    V24 = 240, V16 = 160, V03 = 30, V32 = 320, V19 = 190, V26 = 260, V06 = 60, V35 = 350,
    V13 = 130, V28 = 280, V10 = 100, V37 = 370, V17 = 170, V23 = 230, V21 = 210, V30 = 300,
}

public enum LargeSignedLong : long
{
    M18 = -1800000000000L, P17 = 1700000000000L, Min = long.MinValue, Zero = 0,
    M15 = -150, P15 = 150, M14 = -140, P14 = 140, M13 = -130, P13 = 130,
    M12 = -120, P12 = 120, M11 = -110, P11 = 110, M10 = -100, P10 = 100,
    M09 = -90, P09 = 90, M08 = -80, P08 = 80, M07 = -70, P07 = 70,
    M06 = -60, P06 = 60, M05 = -50, P05 = 50, M04 = -40, P04 = 40,
    M03 = -30, P03 = 30, M02 = -20, P02 = 20, M01 = -10, P01 = 10,
    NegOne = -1, Max = long.MaxValue,
}

public static class Outer
{
    public enum NestedSByte : sbyte { Low = -10, Zero = 0, High = 10 }
}

public static class Entry
{
    private static int Fold(string text)
    {
        if (text == null) return -1;
        int result = text.Length;
        for (int i = 0; i < text.Length; i++)
            result = unchecked(result * 131 + text[i]);
        return result;
    }

    private static int Mix(int a, int b) => unchecked(a * 31 + b);

    private static long Wide(int x) => ((long)x << 32) | (uint)x;
    private static ulong UWide(int x) => ((ulong)(uint)x << 32) | (uint)x;

    // 1. All 8 underlying types: ToString(), ToString("G"), ToString("D"), ToString("X"), ToString("x"), ToString("F")
    public static int AllSByte(int x)
    {
        SignedByte v = x == 0 ? SignedByte.Zero : x == 1 ? SignedByte.One : x == -1 ? SignedByte.Neg :
            x == int.MinValue ? SignedByte.Min : (SignedByte)42;
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("g")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("F")));
        return h;
    }

    public static int AllByte(int x)
    {
        ByteCode v = x == 0 ? ByteCode.Zero : x == 1 ? ByteCode.One : x == -1 ? (ByteCode)255 :
            x == int.MinValue ? ByteCode.Three : (ByteCode)99;
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("")));
        h = Mix(h, Fold(v.ToString((string)null)));
        return h;
    }

    public static int AllShort(int x)
    {
        SignedShort v = x == 0 ? SignedShort.Zero : x == 1 ? SignedShort.DupA : x == -1 ? SignedShort.Neg :
            x == int.MinValue ? SignedShort.Min : (SignedShort)777;
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("F")));
        return h;
    }

    public static int AllUShort(int x)
    {
        Word v = x == 0 ? Word.Zero : x == 1 ? Word.Ten : x == -1 ? Word.Max :
            x == int.MinValue ? Word.Mid : (Word)12345;
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("f")));
        return h;
    }

    public static int AllInt(int x)
    {
        SignedInt v = x == 0 ? SignedInt.Zero : x == 1 ? SignedInt.One : x == -1 ? (SignedInt)(-1) :
            x == int.MinValue ? SignedInt.Min : SignedInt.Max;
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("F")));
        return h;
    }

    public static int AllUInt(int x)
    {
        Word32 v = x == 0 ? Word32.Alpha : x == 1 ? Word32.Beta : x == -1 ? Word32.Max :
            x == int.MinValue ? Word32.Gamma : (Word32)123456789u;
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("F")));
        return h;
    }

    public static int AllLong(int x)
    {
        SignedLong v = x == 0 ? SignedLong.Zero : x == 1 ? SignedLong.Big : x == -1 ? SignedLong.Neg :
            x == int.MinValue ? SignedLong.Min : (SignedLong)Wide(x);
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("F")));
        return h;
    }

    public static int AllULong(int x)
    {
        Word64 v = x == 0 ? Word64.Zero : x == 1 ? Word64.One : x == -1 ? Word64.Max :
            x == int.MinValue ? Word64.High : (Word64)UWide(x);
        int h = Fold(v.ToString());
        h = Mix(h, Fold(v.ToString("G")));
        h = Mix(h, Fold(v.ToString("D")));
        h = Mix(h, Fold(v.ToString("X")));
        h = Mix(h, Fold(v.ToString("x")));
        h = Mix(h, Fold(v.ToString("F")));
        return h;
    }

    // 2. [Flags] across widths (single, multi, composite alias, named/unnamed zero, unmatched bits, Unicode, extra attrs)
    public static int FlagsSmall(int x)
    {
        FlagsByte fb = x == 0 ? FlagsByte.None : x == 1 ? (FlagsByte.A | FlagsByte.B) :
            x == -1 ? (FlagsByte)(FlagsByte.AB | FlagsByte.C | FlagsByte.High) :
            x == int.MinValue ? (FlagsByte)0x40 : (FlagsByte)(FlagsByte.A | FlagsByte.C);
        FlagsSByte fs = x == 0 ? (FlagsSByte)0 : x == 1 ? (FlagsSByte)(FlagsSByte.Bit0 | FlagsSByte.Bit2) :
            x == -1 ? (FlagsSByte)(-1) : x == int.MinValue ? FlagsSByte.Neg :
            (FlagsSByte)(FlagsSByte.Bit1 | FlagsSByte.Neg);
        int h = Fold(fb.ToString());
        h = Mix(h, Fold(fb.ToString("G")));
        h = Mix(h, Fold(fb.ToString("F")));
        h = Mix(h, Fold(fb.ToString("D")));
        h = Mix(h, Fold(fb.ToString("X")));
        h = Mix(h, Fold(fs.ToString()));
        h = Mix(h, Fold(fs.ToString("F")));
        h = Mix(h, Fold(fs.ToString("D")));
        h = Mix(h, Fold(fs.ToString("X")));
        return h;
    }

    public static int FlagsUnicodeAndInt(int x)
    {
        FlagsUnicode fu = x == 0 ? FlagsUnicode.None : x == 1 ? FlagsUnicode.日本語 :
            x == -1 ? (FlagsUnicode)(FlagsUnicode.日本語 | FlagsUnicode.Ελληνικά | FlagsUnicode.ÄÖÜ | FlagsUnicode.High) :
            x == int.MinValue ? (FlagsUnicode)0x1234 : (FlagsUnicode)(FlagsUnicode.Ελληνικά | FlagsUnicode.ÄÖÜ);
        FlagsInt fi = x == 0 ? FlagsInt.None : x == 1 ? (FlagsInt.Both | FlagsInt.Execute) :
            x == -1 ? FlagsInt.All : x == int.MinValue ? (FlagsInt)int.MinValue : (FlagsInt)99;
        int h = Fold(fu.ToString());
        h = Mix(h, Fold(fu.ToString("F")));
        h = Mix(h, Fold(fu.ToString("X")));
        h = Mix(h, Fold(fi.ToString()));
        h = Mix(h, Fold(fi.ToString("G")));
        h = Mix(h, Fold(fi.ToString("F")));
        return h;
    }

    public static int FlagsWide(int x)
    {
        FlagsULong fl = x == 0 ? FlagsULong.None : x == 1 ? (FlagsULong.Low | FlagsULong.Mid) :
            x == -1 ? FlagsULong.All : x == int.MinValue ? (FlagsULong.Low | FlagsULong.High) :
            (FlagsULong)0x123456789abcdef0UL;
        int h = Fold(fl.ToString());
        h = Mix(h, Fold(fl.ToString("G")));
        h = Mix(h, Fold(fl.ToString("F")));
        h = Mix(h, Fold(fl.ToString("D")));
        h = Mix(h, Fold(fl.ToString("X")));
        return h;
    }

    // 3. Large > 32 unsorted enums (Array.Sort IntroSort/PickPivotAndPartition + SpanHelpers.BinarySearch)
    public static int LargeEnums(int x)
    {
        LargeUShort u = x == 0 ? LargeUShort.V00 : x == 1 ? LargeUShort.V17 : x == -1 ? LargeUShort.V39 :
            x == int.MinValue ? (LargeUShort)125 : LargeUShort.V30;
        LargeSignedLong l = x == 0 ? LargeSignedLong.Zero : x == 1 ? LargeSignedLong.P17 :
            x == -1 ? LargeSignedLong.NegOne : x == int.MinValue ? LargeSignedLong.Min :
            (LargeSignedLong)123456789L;
        int h = Fold(u.ToString());
        h = Mix(h, Fold(u.ToString("G")));
        h = Mix(h, Fold(u.ToString("X")));
        h = Mix(h, Fold(l.ToString()));
        h = Mix(h, Fold(l.ToString("G")));
        h = Mix(h, Fold(l.ToString("D")));
        h = Mix(h, Fold(l.ToString("X")));
        return h;
    }

    // 4. Empty enums & nested enum
    public static int EmptyAndNested(int x)
    {
        EmptyByte eb = unchecked((EmptyByte)x);
        EmptyLong el = (EmptyLong)Wide(x);
        Outer.NestedSByte ns = x == 0 ? Outer.NestedSByte.Zero : x < 0 ? Outer.NestedSByte.Low : Outer.NestedSByte.High;
        int h = Fold(eb.ToString());
        h = Mix(h, Fold(eb.ToString("F")));
        h = Mix(h, Fold(eb.ToString("X")));
        h = Mix(h, Fold(el.ToString()));
        h = Mix(h, Fold(el.ToString("D")));
        h = Mix(h, Fold(el.ToString("X")));
        h = Mix(h, Fold(ns.ToString()));
        return h;
    }

    // 5. All 5 entry points: ToString(IFormatProvider), ToString(string, IFormatProvider), boxed Object.ToString, Enum.ToString*
    public static int ProvidersAndBoxed(int x)
    {
        SignedShort s = x == 0 ? SignedShort.Zero : x < 0 ? SignedShort.Neg : SignedShort.High;
        Word64 u = x == 0 ? Word64.Zero : x < 0 ? Word64.Max : Word64.High;
        IFormatProvider inv = CultureInfo.InvariantCulture;
        int h = Fold(s.ToString((IFormatProvider)null));
        h = Mix(h, Fold(s.ToString(inv)));
        h = Mix(h, Fold(s.ToString("X", null)));
        h = Mix(h, Fold(s.ToString("G", inv)));
        h = Mix(h, Fold(s.ToString("", inv)));
        h = Mix(h, Fold(s.ToString((string)null, null)));
        h = Mix(h, Fold(((object)s).ToString()));
        h = Mix(h, Fold(((object)u).ToString()));
        h = Mix(h, Fold(((Enum)u).ToString()));
        h = Mix(h, Fold(((Enum)u).ToString("X")));
        h = Mix(h, Fold(((Enum)u).ToString(inv)));
        h = Mix(h, Fold(((Enum)u).ToString("D", inv)));
        return h;
    }

    // 6. Enum.Format(Type, object, string) with boxed enums AND raw primitives across all 8 widths
    public static int FormatStaticAll(int x)
    {
        int h = Fold(Enum.Format(typeof(SignedByte), unchecked((sbyte)x), "G"));
        h = Mix(h, Fold(Enum.Format(typeof(ByteCode), unchecked((byte)x), "X")));
        h = Mix(h, Fold(Enum.Format(typeof(SignedShort), unchecked((short)x), "D")));
        h = Mix(h, Fold(Enum.Format(typeof(Word), unchecked((ushort)x), "x")));
        h = Mix(h, Fold(Enum.Format(typeof(SignedInt), x, "G")));
        h = Mix(h, Fold(Enum.Format(typeof(Word32), unchecked((uint)x), "X")));
        h = Mix(h, Fold(Enum.Format(typeof(SignedLong), Wide(x), "D")));
        h = Mix(h, Fold(Enum.Format(typeof(Word64), UWide(x), "X")));
        h = Mix(h, Fold(Enum.Format(typeof(FlagsByte), (FlagsByte)(x & 7), "F")));
        h = Mix(h, Fold(Enum.Format(typeof(FlagsULong), (FlagsULong)(x == 0 ? 0UL : (1UL | (1UL << 63))), "f")));
        h = Mix(h, Fold(Enum.Format(typeof(LargeUShort), (LargeUShort)(x == 0 ? 0 : 250), "G")));
        return h;
    }

    // 7. Caching, ReferenceEquals identity, and GC survival
    public static int CacheAndGc(int x)
    {
        SignedInt si = x == 0 ? SignedInt.Zero : x > 0 ? SignedInt.One : SignedInt.Min;
        FlagsUnicode fu = x == 0 ? FlagsUnicode.None : FlagsUnicode.日本語;
        string a = si.ToString();
        string b = si.ToString("G");
        string c = Enum.Format(typeof(SignedInt), si, "F");
        string d = fu.ToString();
        GC.Collect();
        string e = si.ToString("G");
        string f = fu.ToString("G");
        int flags = (object.ReferenceEquals(a, b) ? 1 : 0)
                  | (object.ReferenceEquals(a, c) ? 2 : 0)
                  | (a == e ? 4 : 0)
                  | (d == f ? 8 : 0);
        return Mix(flags, Mix(Mix(Fold(a), Fold(d)), Mix(Fold(e), Fold(f))));
    }

    // 8. FormatException (exact HResult, ParamName == null, exact Message) + same-context recovery
    public static int ErrorFormat(int x)
    {
        int err = 0;
        try
        {
            if (x == 0) return Fold(((SignedLong)x).ToString("Q"));
            if (x == 1) return Fold(((ByteCode)x).ToString("DX"));
            if (x == -1) return Fold(Enum.Format(typeof(SignedInt), 1, ""));
            if (x == int.MinValue) return Fold(Enum.Format(typeof(Word64), 0UL, "Z"));
            return Fold(((FlagsByte)1).ToString("GG", CultureInfo.InvariantCulture));
        }
        catch (FormatException e)
        {
            err = Mix(e.HResult, Fold(e.Message));
        }
        // Same-context recovery after FormatException
        return Mix(err, Fold(((SignedLong)(x & 1)).ToString("G")));
    }

    // 9. ArgumentNullException (enumType, value, format) with exact HResult, ParamName, Message + recovery
    public static int ErrorNull(int x)
    {
        int err = 0;
        try
        {
            if (x == 0) return Fold(Enum.Format(null, 0, "G"));
            if (x == 1) return Fold(Enum.Format(typeof(SignedInt), null, "G"));
            if (x == -1) return Fold(Enum.Format(typeof(SignedLong), 0L, null));
            if (x == int.MinValue) return Fold(Enum.Format(null, null, null));
            return Fold(Enum.Format(typeof(ByteCode), null, "X"));
        }
        catch (ArgumentNullException e)
        {
            err = Mix(e.HResult, Mix(Fold(e.ParamName), Fold(e.Message)));
        }
        return Mix(err, Fold(Enum.Format(typeof(ByteCode), (byte)1, "G")));
    }

    // 10. ArgumentException (non-enum type, wrong enum type, nested enum type, wrong underlying primitive, string, class) + recovery
    public static int ErrorArgument(int x)
    {
        int err = 0;
        try
        {
            if (x == 0) return Fold(Enum.Format(typeof(int), 0, "G"));
            if (x == 1) return Fold(Enum.Format(typeof(SignedLong), (SignedInt)1, "G"));
            if (x == -1) return Fold(Enum.Format(typeof(Outer.NestedSByte), (SignedByte)1, "D"));
            if (x == int.MinValue) return Fold(Enum.Format(typeof(Word64), (long)x, "X"));
            return Fold(Enum.Format(typeof(ByteCode), new Marker(), "G"));
        }
        catch (ArgumentException e)
        {
            err = Mix(e.HResult, Mix(Fold(e.ParamName), Fold(e.Message)));
        }
        return Mix(err, Fold(((Outer.NestedSByte)10).ToString("G")));
    }

    public static int ErrorStringArg(int x)
    {
        int err = 0;
        try
        {
            if (x < 0) return Fold(Enum.Format(typeof(SignedByte), "0", "G"));
            return Fold(Enum.Format(typeof(SignedLong), x, "D"));
        }
        catch (ArgumentException e)
        {
            err = Mix(e.HResult, Mix(Fold(e.ParamName), Fold(e.Message)));
        }
        return Mix(err, Fold(Enum.Format(typeof(SignedLong), SignedLong.Big, "X")));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods =
        [
            AllSByte, AllByte, AllShort, AllUShort, AllInt, AllUInt, AllLong, AllULong,
            FlagsSmall, FlagsUnicodeAndInt, FlagsWide, LargeEnums, EmptyAndNested,
            ProvidersAndBoxed, FormatStaticAll, CacheAndGc,
            ErrorFormat, ErrorNull, ErrorArgument, ErrorStringArg
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
