#nullable disable
#pragma warning disable CS0618 // Exercise the two retained IFormatProvider overloads.
using System;

[Flags]
internal enum AccessMode : int
{
    All = -1, Write = 2, None = 0, Read = 1, Execute = 4, Both = Read | Write, 日本語 = 16
}

internal enum PlainMode : int { High = int.MinValue, Lower = 1, Other = 2, Alias = 2 }
internal enum EmptyMode : int {}

public static class EnumCases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int code = 0;
        for (int i = 0; i < text.Length; ++i) code = unchecked(code * 31 + text[i]);
        return code;
    }

    private static string Input(int x) =>
        x < 0 ? (x == -1 ? "日本語" : "-2147483648") : x == 0 ? " Write, Read " : x == 1 ? "Execute" : "+2147483647";

    public static int GenericLookup(int x) =>
        Hash(Enum.GetName((AccessMode)x)) ^ (Enum.IsDefined((PlainMode)x) ? 73 : 0);

    public static int Lookup(int x) =>
        Hash(Enum.GetName(typeof(AccessMode), x)) ^ (Enum.IsDefined(typeof(PlainMode), x) ? 73 : 0)
        ^ (Enum.IsDefined(typeof(AccessMode), x < 0 ? "Read" : "read") ? 17 : 0);

    public static int Names(int x)
    {
        string[] a = Enum.GetNames<AccessMode>();
        string[] b = Enum.GetNames(typeof(PlainMode));
        int before = Hash(a[0]);
        a[0] = "changed";
        return before ^ Hash(Enum.GetNames<AccessMode>()[0]) ^ Hash(a[x & 3]) ^ Hash(b[x & 3]);
    }

    public static int Values(int x)
    {
        var values = Enum.GetValues<AccessMode>();
        int total = 0;
        for (int i = 0; i < values.Length; ++i) total = unchecked(total * 17 + (int)values[i]);
        values[0] = (AccessMode)x;
        return total ^ (int)values[0] ^ (int)Enum.GetValues<AccessMode>()[0];
    }

    public static int Underlying(int x) =>
        Enum.GetValues(typeof(AccessMode)).Length + Enum.GetValuesAsUnderlyingType<PlainMode>().Length * 10
        + Enum.GetValuesAsUnderlyingType(typeof(AccessMode)).Length * 100
        + (object.ReferenceEquals(Enum.GetUnderlyingType(typeof(AccessMode)), typeof(int)) ? x : ~x);

    public static int Parse(int x) =>
        (int)Enum.Parse<AccessMode>(Input(x)) ^ (int)Enum.Parse<AccessMode>(x < 0 ? "rEaD" : "wRite", true);

    public static int ParseSpan(int x) =>
        (int)Enum.Parse<AccessMode>((ReadOnlySpan<char>)Input(x))
        ^ (int)Enum.Parse<AccessMode>((ReadOnlySpan<char>)"eXecute", true);

    public static int ParseBox(int x) =>
        (int)(AccessMode)Enum.Parse(typeof(AccessMode), Input(x))
        ^ (int)(AccessMode)Enum.Parse(typeof(AccessMode), "rEaD", true);

    public static int ParseBoxSpan(int x) =>
        (int)(AccessMode)Enum.Parse(typeof(AccessMode), (ReadOnlySpan<char>)Input(x))
        ^ (int)(AccessMode)Enum.Parse(typeof(AccessMode), (ReadOnlySpan<char>)"write", true);

    public static int TryParse(int x)
    {
        bool ok = Enum.TryParse<AccessMode>(Input(x), out var a);
        bool valid = Enum.TryParse<AccessMode>(x < 0 ? "read" : "unknown", true, out var b);
        return (ok ? (int)a : 100) ^ (int)b ^ (valid ? 7 : 12);
    }

    public static int TryParseSpan(int x)
    {
        bool ok = Enum.TryParse<AccessMode>((ReadOnlySpan<char>)Input(x), out var a);
        bool valid = Enum.TryParse<AccessMode>((ReadOnlySpan<char>)(x < 0 ? "read" : "Read,"), true, out var b);
        return (ok ? (int)a : 100) ^ (int)b ^ (valid ? 7 : 12);
    }

    public static int TryParseBox(int x)
    {
        bool ok = Enum.TryParse(typeof(AccessMode), Input(x), out object a);
        bool valid = Enum.TryParse(typeof(AccessMode), x < 0 ? "read" : null, true, out object b);
        return (ok ? (int)(AccessMode)a : 100) ^ (b == null ? 99 : (int)(AccessMode)b) ^ (valid ? 7 : 12);
    }

    public static int TryParseBoxSpan(int x)
    {
        bool ok = Enum.TryParse(typeof(AccessMode), (ReadOnlySpan<char>)Input(x), out object a);
        bool valid = Enum.TryParse(typeof(AccessMode), (ReadOnlySpan<char>)(x < 0 ? "read" : " "), true, out object b);
        return (ok ? (int)(AccessMode)a : 100) ^ (b == null ? 99 : (int)(AccessMode)b) ^ (valid ? 7 : 12);
    }

    public static int Failures(int x)
    {
        try
        {
            string bad = x == 0 ? null : x < 0 ? "99999999999" : "Read,Missing";
            return (int)Enum.Parse<AccessMode>(bad);
        }
        catch (ArgumentNullException) { return 10; }
        catch (OverflowException) { return 20; }
        catch (ArgumentException) { return 30; }
    }

    public static int ConvertSmall(int x)
    {
        int value = (int)(AccessMode)Enum.ToObject(typeof(AccessMode), unchecked((byte)x));
        value = unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), unchecked((sbyte)x)));
        value = unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), unchecked((short)x)));
        return unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), unchecked((ushort)x)));
    }

    public static int ConvertLarge(int x)
    {
        int value = (int)(AccessMode)Enum.ToObject(typeof(AccessMode), x);
        value = unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), (uint)x));
        value = unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), (long)x));
        value = unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), (ulong)x));
        return unchecked(value * 17 + (int)(AccessMode)Enum.ToObject(typeof(AccessMode), (object)x));
    }

    public static int Format(int x)
    {
        object boxed = (AccessMode)(x & 7);
        return Hash(Enum.Format(typeof(AccessMode), boxed, "F"))
            ^ Hash(Enum.Format(typeof(PlainMode), x, "X")) ^ Hash(Enum.Format(typeof(PlainMode), x, "D"));
    }

    public static int Instance(int x)
    {
        Enum value = (AccessMode)x;
        return value.CompareTo(AccessMode.Read) ^ (int)value.GetTypeCode()
            ^ (value.HasFlag(AccessMode.Write) ? 2 : 4) ^ (value.Equals(AccessMode.None) ? 8 : 16);
    }

    public static int Text(int x)
    {
        Enum value = (AccessMode)(x & 7);
        return Hash(value.ToString("D"))
            ^ Hash(value.ToString((IFormatProvider)null)) * 31 ^ Hash(value.ToString("X", null));
    }

    public static int TryFormat(int x)
    {
        char[] buffer = new char[x < 0 ? 3 : 16];
        bool ok = Enum.TryFormat((AccessMode)(x & 7), buffer, out int count, "G");
        return count * 97 + (ok ? buffer[0] : 500);
    }

    public static int Empty(int x) =>
        Enum.GetNames<EmptyMode>().Length ^ Enum.GetValues<EmptyMode>().Length
        ^ (Enum.IsDefined((EmptyMode)x) ? 1 : 0);

    public static int SameName(int x)
    {
        var index = x & 3;
        Enum boxed = (AccessMode)index;
        string a = Enum.GetName((AccessMode)index);
        string b = Enum.GetName(typeof(AccessMode), index);
        string c = Enum.GetNames<AccessMode>()[index];
        string d = boxed.ToString("G");
        string e = Enum.Format(typeof(AccessMode), boxed, "F");
        return (object.ReferenceEquals(a, b) ? 1 : 0) | (object.ReferenceEquals(a, c) ? 2 : 0)
            | (object.ReferenceEquals(a, d) ? 4 : 0) | (object.ReferenceEquals(a, e) ? 8 : 0)
            | (object.ReferenceEquals(a, "Read") ? 16 : 0);
    }

    public static int ParseWhitespace(int x)
    {
        string text = x < 0 ? "-2147483648\0" : x == 0 ? "\u00a0+001\u00a0" : "23\0";
        try { return (int)Enum.Parse<AccessMode>(text); }
        catch (ArgumentException) { return -33; }
    }

    public static int ParseTail(int x)
    {
        string text = x == int.MinValue ? "\u00a0-42 \t\0\0"
            : x == int.MaxValue ? "2\0 " : x < 0 ? "Read\0" : x == 0 ? "\u00a0Read\u00a0" : "3\u3000";
        bool ok = Enum.TryParse<AccessMode>((ReadOnlySpan<char>)text, out var value);
        return ok ? (int)value : -33;
    }

    public static int ToObjectBool(int x) =>
        (int)(AccessMode)Enum.ToObject(typeof(AccessMode), (object)(x > 0));

    public static int ToObjectChar(int x) =>
        (int)(AccessMode)Enum.ToObject(typeof(AccessMode), (object)unchecked((char)x));

    public static int TypeTests(int x)
    {
        object a = (AccessMode)x, b = x, c = (PlainMode)x;
        return (a is AccessMode ? 1 : 0) | (a is PlainMode ? 2 : 0) | (a is int ? 4 : 0)
            | (b is AccessMode ? 8 : 0) | (c is AccessMode ? 16 : 0)
            | (c is PlainMode ? 32 : 0) | (b is int ? 64 : 0);
    }

    public static int Equality(int x)
    {
        object a = (AccessMode)x, b = (PlainMode)x, c = x, d = (AccessMode)x;
        return (a.Equals(b) ? 1 : 0) | (a.Equals(c) ? 2 : 0) | (a.Equals(d) ? 4 : 0)
            | (object.Equals(a, d) ? 8 : 0);
    }

    public static int Unbox(int x)
    {
        object value = (AccessMode)x;
        int first = (int)(PlainMode)value;
        int second = (int)(AccessMode)(object)x;
        return unchecked(first * 31 + second * 17 + (int)value);
    }

    public static int WrongUnderlying(int x)
    {
        object boxed = unchecked((uint)x);
        try { return (int)(AccessMode)boxed; }
        catch (InvalidCastException) { return -6; }
    }

    public static int WrongType(int x)
    {
        Enum value = (AccessMode)x;
        try
        {
            if (x == 0) return value.HasFlag(null) ? 1 : 2;
            if (x < 0) return value.CompareTo((PlainMode)x);
            return value.HasFlag((PlainMode)x) ? 3 : 4;
        }
        catch (ArgumentNullException) { return -7; }
        catch (ArgumentException) { return -9; }
    }

    public static int WrongFormat(int x)
    {
        try
        {
            if (x < 0) return Enum.Format(typeof(AccessMode), (PlainMode)x, "D").Length;
            return Enum.Format(typeof(AccessMode), x, x == 0 ? "q" : "ZD").Length;
        }
        catch (FormatException) { return -11; }
        catch (ArgumentException) { return -13; }
    }
}
