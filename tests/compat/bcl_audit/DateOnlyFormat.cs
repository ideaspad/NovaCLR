#nullable disable
using System;
using System.Globalization;

public static class DateOnlyFormat
{
    private static int Hash(string s)
    {
        if (s == null) return -1;
        int h = s.Length;
        for (int i = 0; i < s.Length; ++i)
            h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int HashChars(ReadOnlySpan<char> s)
    {
        int h = s.Length;
        for (int i = 0; i < s.Length; ++i)
            h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int HashBytes(ReadOnlySpan<byte> s)
    {
        int h = s.Length;
        for (int i = 0; i < s.Length; ++i)
            h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static DateOnly Pick(int x)
    {
        if (x == 0) return new DateOnly(2024, 2, 29);
        if (x == 1) return DateOnly.MinValue;
        if (x == -1) return DateOnly.MaxValue;
        if (x == int.MinValue) return new DateOnly(1900, 3, 1);
        return new DateOnly(2000, 2, 29);
    }

    public static int StandardStrings(int x)
    {
        DateOnly d = Pick(x);
        int h = Hash(d.ToString());
        h = unchecked(h * 31 + Hash(d.ToShortDateString()));
        h = unchecked(h * 31 + Hash(d.ToLongDateString()));
        h = unchecked(h * 31 + Hash(d.ToString((string)null)));
        h = unchecked(h * 31 + Hash(d.ToString("")));
        h = unchecked(h * 31 + Hash(d.ToString("d")));
        h = unchecked(h * 31 + Hash(d.ToString("D")));
        h = unchecked(h * 31 + Hash(d.ToString("m")));
        h = unchecked(h * 31 + Hash(d.ToString("M")));
        h = unchecked(h * 31 + Hash(d.ToString("y")));
        h = unchecked(h * 31 + Hash(d.ToString("Y")));
        h = unchecked(h * 31 + Hash(d.ToString(CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(d.ToString("D", CultureInfo.InvariantCulture)));
        return h;
    }

    public static int RoundTripAndRfc(int x)
    {
        DateOnly d = Pick(x);
        string o1 = d.ToString("O");
        string o2 = d.ToString("o");
        string o3 = d.ToString("O", CultureInfo.InvariantCulture);
        string r1 = d.ToString("R");
        string r2 = d.ToString("r");
        string r3 = d.ToString("R", CultureInfo.InvariantCulture);
        if (o1 != o2 || o1 != o3 || o1.Length != 10) return -1;
        if (r1 != r2 || r1 != r3 || r1.Length != 16) return -2;
        return unchecked(Hash(o1) * 31 + Hash(r1));
    }

    public static int CustomStrings(int x)
    {
        DateOnly d = Pick(x);
        int h = Hash(d.ToString("yyyy-MM-dd"));
        h = unchecked(h * 31 + Hash(d.ToString("dddd, dd MMMM yyyy", null)));
        h = unchecked(h * 31 + Hash(d.ToString("ddd, d MMM yy", CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(d.ToString("yyyy/MM/dd")));
        h = unchecked(h * 31 + Hash(d.ToString("'Year:' yyyy")));
        h = unchecked(h * 31 + Hash(d.ToString("\"Day\" dd")));
        h = unchecked(h * 31 + Hash(d.ToString("yyyy\\-MM\\-dd")));
        h = unchecked(h * 31 + Hash(d.ToString("%d")));
        h = unchecked(h * 31 + Hash(d.ToString("%M")));
        h = unchecked(h * 31 + Hash(d.ToString("%y")));
        return h;
    }

    public static int EraAndWideYear(int x)
    {
        DateOnly d = Pick(x);
        string era = d.ToString("gg yyyy", CultureInfo.InvariantCulture);
        string wide5 = d.ToString("yyyyy", CultureInfo.InvariantCulture);
        string wide6 = d.ToString("yyyyyy", CultureInfo.InvariantCulture);
        return unchecked(Hash(era) * 31 + Hash(wide5) * 17 + Hash(wide6));
    }

    public static int LongCustomGrow(int x)
    {
        DateOnly d = Pick(x);
        // > 256 output chars so ValueListBuilder<char>.Grow rents from ArrayPool<char>.Shared.
        string block = "'[DATE='yyyy-MM-dd' 'dddd' 'MMMM'] '";
        string longFmt = block + block + block + block + block + block + block + block;
        string text = d.ToString(longFmt, CultureInfo.InvariantCulture);
        char[] exact = new char[text.Length];
        if (!d.TryFormat(exact, out int n, longFmt.AsSpan(), CultureInfo.InvariantCulture) || n != text.Length)
            return -1;
        char[] shortBuf = new char[text.Length - 1];
        int m = 77;
        if (d.TryFormat(shortBuf, out m, longFmt.AsSpan(), CultureInfo.InvariantCulture) || m != 0)
            return -2;
        return unchecked(Hash(text) * 31 + HashChars(exact));
    }

    public static int TryFormatChars(int x)
    {
        DateOnly d = Pick(x);
        char[] backing = new char[64];
        for (int i = 0; i < backing.Length; ++i) backing[i] = '#';
        Span<char> buf = backing;
        int h = 0;

        // Exact-fit & too-short for O (10)
        int n = 99;
        if (d.TryFormat(buf.Slice(2, 9), out n, "O".AsSpan(), null) || n != 0) return -1;
        if (!d.TryFormat(buf.Slice(2, 10), out n, "O".AsSpan(), null) || n != 10) return -2;
        if (backing[1] != '#' || backing[12] != '#') return -3;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));

        // Exact-fit & too-short for R (16)
        if (d.TryFormat(buf.Slice(2, 15), out n, "r".AsSpan(), null) || n != 0) return -4;
        if (!d.TryFormat(buf.Slice(2, 16), out n, "R".AsSpan(), null) || n != 16) return -5;
        if (backing[1] != '#' || backing[18] != '#') return -6;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));

        // Empty format -> "d", plus "D", "M", "Y", and custom
        if (!d.TryFormat(buf.Slice(2, 10), out n, ReadOnlySpan<char>.Empty, null) || n != 10) return -7;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        if (d.TryFormat(buf.Slice(2, 5), out n, "D".AsSpan(), CultureInfo.InvariantCulture) || n != 0) return -8;
        if (!d.TryFormat(buf.Slice(2, 48), out n, "D".AsSpan(), CultureInfo.InvariantCulture)) return -9;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        if (!d.TryFormat(buf.Slice(2, 32), out n, "M".AsSpan(), null)) return -10;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        if (!d.TryFormat(buf.Slice(2, 32), out n, "Y".AsSpan(), null)) return -11;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        if (!d.TryFormat(buf.Slice(2, 48), out n, "'ISO:' yyyy/MM/dd (gg)".AsSpan(), null)) return -12;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        return h;
    }

    public static int TryFormatUtf8(int x)
    {
        DateOnly d = Pick(x);
        byte[] backing = new byte[80];
        for (int i = 0; i < backing.Length; ++i) backing[i] = 0x5A;
        Span<byte> buf = backing;
        int h = 0;

        // Exact-fit & too-short for O (10)
        int n = 99;
        if (d.TryFormat(buf.Slice(2, 9), out n, "o".AsSpan(), null) || n != 0) return -1;
        if (!d.TryFormat(buf.Slice(2, 10), out n, "O".AsSpan(), null) || n != 10) return -2;
        if (backing[1] != 0x5A || backing[12] != 0x5A) return -3;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        // Exact-fit & too-short for R (16)
        if (d.TryFormat(buf.Slice(2, 15), out n, "R".AsSpan(), null) || n != 0) return -4;
        if (!d.TryFormat(buf.Slice(2, 16), out n, "r".AsSpan(), null) || n != 16) return -5;
        if (backing[1] != 0x5A || backing[18] != 0x5A) return -6;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        // Standard "d", "D", "M", "Y"
        if (!d.TryFormat(buf.Slice(2, 10), out n, ReadOnlySpan<char>.Empty, null) || n != 10) return -7;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));
        if (d.TryFormat(buf.Slice(2, 5), out n, "D".AsSpan(), CultureInfo.InvariantCulture) || n != 0) return -8;
        if (!d.TryFormat(buf.Slice(2, 48), out n, "D".AsSpan(), CultureInfo.InvariantCulture)) return -9;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        // Non-ASCII UTF-8 custom literals: exercises AppendChar<byte> -> Rune.EncodeToUtf8!
        if (!d.TryFormat(buf.Slice(2, 48), out n, "yyyy'\u5E74'MM'\u6708'dd'\u65E5'".AsSpan(), null)) return -10;
        if (n != 17) return -11;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));
        // Too short for UTF-8 multi-byte expansion (16 < 17)
        if (d.TryFormat(buf.Slice(2, 16), out n, "yyyy'\u5E74'MM'\u6708'dd'\u65E5'".AsSpan(), null) || n != 0) return -12;
        return h;
    }

    public static int CustomProviders(int x)
    {
        DateOnly d = Pick(x);
        var dtfi = new DateTimeFormatInfo();
        dtfi.ShortDatePattern = "yyyy.MM.dd";
        dtfi.LongDatePattern = "dddd / dd / MMMM / yyyy";
        dtfi.DateSeparator = ".";
        dtfi.MonthDayPattern = "dd MMM";
        dtfi.YearMonthPattern = "MMMM-yyyy";
        int h = Hash(d.ToString(dtfi));
        h = unchecked(h * 31 + Hash(d.ToString("d", dtfi)));
        h = unchecked(h * 31 + Hash(d.ToString("D", dtfi)));
        h = unchecked(h * 31 + Hash(d.ToString("M", dtfi)));
        h = unchecked(h * 31 + Hash(d.ToString("Y", dtfi)));
        h = unchecked(h * 31 + Hash(d.ToString("yyyy/MM/dd", dtfi)));
        h = unchecked(h * 31 + Hash(d.ToString(DateTimeFormatInfo.InvariantInfo)));

        char[] cbuf = new char[48];
        if (!d.TryFormat(cbuf, out int cn, "d".AsSpan(), dtfi)) return -1;
        h = unchecked(h * 31 + HashChars(cbuf.AsSpan(0, cn)));

        byte[] bbuf = new byte[48];
        dtfi.DateSeparator = "\u30FB"; // U+30FB KATAKANA MIDDLE DOT (3 UTF-8 bytes)
        if (!d.TryFormat(bbuf, out int bn, "yyyy/MM/dd".AsSpan(), dtfi)) return -2;
        h = unchecked(h * 31 + HashBytes(bbuf.AsSpan(0, bn)));

        var ci = new CultureInfo("");
        ci.DateTimeFormat.ShortDatePattern = "dd-MM-yyyy";
        h = unchecked(h * 31 + Hash(d.ToString(ci)));
        h = unchecked(h * 31 + Hash(d.ToString("d", ci)));
        return h;
    }

    public static int ConstrainedObjectToString(int x)
    {
        DateOnly d = Pick(x);
        string a = d.ToString();
        string b = d.ToShortDateString();
        if (a != b) return -1;
        return Hash(a);
    }

    public static int InvalidToString(int x)
    {
        DateOnly d = Pick(x);
        string[] bads = { "T", "t", "f", "F", "g", "G", "s", "u", "U", "x", "HH:mm", "yyyy-MM-dd HH", "yyyy 'unclosed", "yyyy \"unclosed", "yyyy\\", "yyyy %" };
        int idx = x == 0 ? 0 : x == 1 ? 4 : x == -1 ? 8 : x == int.MinValue ? 12 : 13;
        int h = 0;
        for (int k = 0; k < 4; ++k)
        {
            string spec = bads[(idx + k) % bads.Length];
            try
            {
                _ = d.ToString(spec, CultureInfo.InvariantCulture);
                return -1 - k;
            }
            catch (FormatException e)
            {
                h = unchecked(h * 31 + Hash(e.Message));
            }
        }
        // Same-method recovery after FormatException unwinds
        h = unchecked(h * 31 + Hash(d.ToString("O")));
        return h;
    }

    public static int InvalidTryFormat(int x)
    {
        DateOnly d = Pick(x);
        string[] bads = { "T", "x", "HH:mm", "yyyy-MM-dd HH", "yyyy 'unclosed", "yyyy\\", "yyyy %" };
        int idx = x == 0 ? 0 : x == 1 ? 2 : x == -1 ? 4 : x == int.MinValue ? 5 : 6;
        char[] cbuf = new char[64];
        byte[] bbuf = new byte[64];
        int h = 0;
        for (int k = 0; k < 3; ++k)
        {
            string spec = bads[(idx + k) % bads.Length];
            try
            {
                _ = d.TryFormat(cbuf, out _, spec.AsSpan(), CultureInfo.InvariantCulture);
                return -1 - k;
            }
            catch (FormatException e)
            {
                h = unchecked(h * 31 + Hash(e.Message));
            }
            try
            {
                _ = d.TryFormat(bbuf, out _, spec.AsSpan(), CultureInfo.InvariantCulture);
                return -10 - k;
            }
            catch (FormatException e)
            {
                h = unchecked(h * 31 + Hash(e.Message));
            }
        }
        // Same-method recovery after FormatException unwinds
        if (!d.TryFormat(cbuf, out int cn, "O".AsSpan(), null)) return -20;
        if (!d.TryFormat(bbuf, out int bn, "R".AsSpan(), null)) return -21;
        h = unchecked(h * 31 + HashChars(cbuf.AsSpan(0, cn)) * 17 + HashBytes(bbuf.AsSpan(0, bn)));
        return h;
    }

    public static int StackAndGc(int x)
    {
        DateOnly d = Pick(x);
        char[] scArr = new char[40];
        Span<char> sc = scArr;
        Span<byte> sb = stackalloc byte[48];
        for (int i = 0; i < sc.Length; ++i) sc[i] = '~';
        for (int i = 0; i < sb.Length; ++i) sb[i] = 0x7E;

        int h = 0;
        if (!d.TryFormat(sc.Slice(1, 10), out int cn, "O".AsSpan(), null) || cn != 10) return -1;
        if (sc[0] != '~' || sc[11] != '~') return -2;
        h = unchecked(h * 31 + HashChars(sc.Slice(1, cn)));

        if (!d.TryFormat(sc.Slice(1, 16), out cn, "R".AsSpan(), null) || cn != 16) return -3;
        if (sc[0] != '~' || sc[17] != '~') return -4;
        h = unchecked(h * 31 + HashChars(sc.Slice(1, cn)));

        // Exercises 2-byte UTF-8 (U+00E9) + 3-byte UTF-8 (U+5E74) Rune encoding on stackalloc byte span.
        if (!d.TryFormat(sb.Slice(1, 32), out int bn, "yyyy'\u00E9'MM'\u5E74'dd".AsSpan(), null)) return -5;
        if (bn != 13 || sb[0] != 0x7E || sb[14] != 0x7E) return -6;
        h = unchecked(h * 31 + HashBytes(sb.Slice(1, bn)));

        // Re-mutate DateSeparator on the same DateTimeFormatInfo across UTF-8 TryFormat calls
        // and interleave GC.Collect() to verify cache invalidation and GC root liveness.
        var dtfi = new DateTimeFormatInfo();
        dtfi.DateSeparator = ".";
        string s1 = d.ToString("yyyy/MM/dd", dtfi);
        if (!d.TryFormat(sb, out bn, "yyyy/MM/dd".AsSpan(), dtfi)) return -7;
        h = unchecked(h * 31 + HashBytes(sb.Slice(0, bn)));

        GC.Collect();

        dtfi.DateSeparator = "\u30FB";
        if (!d.TryFormat(sb, out bn, "yyyy/MM/dd".AsSpan(), dtfi)) return -8;
        h = unchecked(h * 31 + HashBytes(sb.Slice(0, bn)));

        dtfi.DateSeparator = "-";
        if (!d.TryFormat(sb, out bn, "yyyy/MM/dd".AsSpan(), dtfi)) return -9;
        h = unchecked(h * 31 + HashBytes(sb.Slice(0, bn)));

        GC.Collect();

        string s2 = d.ToString("D", CultureInfo.InvariantCulture);
        h = unchecked(h * 31 + Hash(s1) * 17 + Hash(s2));
        return h;
    }

    public static int Control(int x)
    {
        DateOnly d = new DateOnly(2024, 2, 29).AddDays(x & 7);
        return d.DayNumber ^ d.Year ^ d.Month ^ d.Day;
    }
}
