#nullable disable
using System;
using System.Globalization;

public static class DateTimeOffsetFormat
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

    private static DateTimeOffset Pick(int x)
    {
        if (x == 0)
        {
            var off = new TimeSpan(8L * 36000000000L);
            return new DateTimeOffset(new DateTimeOffset(2024, 2, 29, 14, 35, 42, 123, off).Ticks + 4567L, off);
        }
        if (x == 1) return DateTimeOffset.MinValue;
        if (x == -1) return DateTimeOffset.MaxValue;
        if (x == int.MinValue)
        {
            var off = new TimeSpan(-330L * 600000000L);
            return new DateTimeOffset(new DateTimeOffset(1999, 12, 31, 23, 59, 59, 987, off).Ticks + 6543L, off);
        }
        return new DateTimeOffset(1970, 1, 1, 0, 0, 0, TimeSpan.Zero);
    }

    public static int StandardStrings(int x)
    {
        DateTimeOffset dto = Pick(x);
        int h = Hash(dto.ToString());
        h = unchecked(h * 31 + Hash(dto.ToString((string)null)));
        h = unchecked(h * 31 + Hash(dto.ToString("")));
        h = unchecked(h * 31 + Hash(dto.ToString("d")));
        h = unchecked(h * 31 + Hash(dto.ToString("D")));
        h = unchecked(h * 31 + Hash(dto.ToString("t")));
        h = unchecked(h * 31 + Hash(dto.ToString("T")));
        h = unchecked(h * 31 + Hash(dto.ToString("f")));
        h = unchecked(h * 31 + Hash(dto.ToString("F")));
        h = unchecked(h * 31 + Hash(dto.ToString("g")));
        h = unchecked(h * 31 + Hash(dto.ToString("G")));
        h = unchecked(h * 31 + Hash(dto.ToString("m")));
        h = unchecked(h * 31 + Hash(dto.ToString("M")));
        h = unchecked(h * 31 + Hash(dto.ToString("y")));
        h = unchecked(h * 31 + Hash(dto.ToString("Y")));
        h = unchecked(h * 31 + Hash(dto.ToString(CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(dto.ToString("G", CultureInfo.InvariantCulture)));
        return h;
    }

    public static int RoundTripRfcSortableUniversal(int x)
    {
        DateTimeOffset dto = Pick(x);
        string o1 = dto.ToString("O");
        string o2 = dto.ToString("o");
        string o3 = dto.ToString("O", CultureInfo.InvariantCulture);
        string r1 = dto.ToString("R");
        string r2 = dto.ToString("r");
        string s1 = dto.ToString("s");
        string u1 = dto.ToString("u");
        if (o1 != o2 || o1 != o3 || o1.Length != 33) return -1;
        if (r1 != r2 || r1.Length != 29) return -2;
        if (s1.Length != 19 || u1.Length != 20) return -3;
        int h = Hash(o1);
        h = unchecked(h * 31 + Hash(r1));
        h = unchecked(h * 31 + Hash(s1));
        h = unchecked(h * 31 + Hash(u1));
        return h;
    }

    public static int OffsetsAndFractions(int x)
    {
        DateTimeOffset dto = Pick(x);
        int h = Hash(dto.ToString("yyyy-MM-dd HH:mm:ss.fffffff zzz", CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + Hash(dto.ToString("yyyy-MM-dd hh:mm:ss.FFF tt zz", CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(dto.ToString("yyyy-MM-dd H:m:s.ff t z", CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(dto.ToString("yyyy-MM-dd'T'HH:mm:ss.fK", CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(dto.ToString("dddd, dd MMMM yyyy gg HH:mm:ss zzz", CultureInfo.InvariantCulture)));
        // Explicitly cover +00:00, +08:00, -05:30, +14:00, -14:00
        var utc = new DateTimeOffset(2025, 6, 15, 9, 5, 3, 50, TimeSpan.Zero);
        var pos = new DateTimeOffset(2025, 6, 15, 9, 5, 3, 50, TimeSpan.FromHours(8));
        var neg = new DateTimeOffset(2025, 6, 15, 9, 5, 3, 50, TimeSpan.FromMinutes(-330));
        var maxOff = new DateTimeOffset(2025, 6, 15, 9, 5, 3, 0, TimeSpan.FromHours(14));
        var minOff = new DateTimeOffset(2025, 6, 15, 9, 5, 3, 0, TimeSpan.FromHours(-14));
        h = unchecked(h * 31 + Hash(utc.ToString("K|z|zz|zzz")));
        h = unchecked(h * 31 + Hash(pos.ToString("K|z|zz|zzz")));
        h = unchecked(h * 31 + Hash(neg.ToString("K|z|zz|zzz")));
        h = unchecked(h * 31 + Hash(maxOff.ToString("O")));
        h = unchecked(h * 31 + Hash(minOff.ToString("O")));
        return h;
    }

    public static int LongCustomGrow(int x)
    {
        DateTimeOffset dto = Pick(x);
        string block = "'[DTO='yyyy-MM-dd' 'HH:mm:ss.fff' 'zzz'] '";
        string longFmt = block + block + block + block + block + block + block + block;
        string text = dto.ToString(longFmt, CultureInfo.InvariantCulture);
        char[] exact = new char[text.Length];
        if (!dto.TryFormat(exact, out int n, longFmt.AsSpan(), CultureInfo.InvariantCulture) || n != text.Length)
            return -1;
        char[] shortBuf = new char[text.Length - 1];
        int m = 77;
        if (dto.TryFormat(shortBuf, out m, longFmt.AsSpan(), CultureInfo.InvariantCulture) || m != 0)
            return -2;
        return unchecked(Hash(text) * 31 + HashChars(exact));
    }

    public static int TryFormatChars(int x)
    {
        DateTimeOffset dto = Pick(x);
        char[] backing = new char[96];
        for (int i = 0; i < backing.Length; ++i) backing[i] = '#';
        Span<char> buf = backing;
        int h = 0;
        int n = 99;

        // O (33 chars): too short + exact
        if (dto.TryFormat(buf.Slice(2, 32), out n, "O".AsSpan(), null) || n != 0) return -1;
        if (!dto.TryFormat(buf.Slice(2, 33), out n, "O".AsSpan(), null) || n != 33) return -2;
        if (backing[1] != '#' || backing[35] != '#') return -3;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));

        // R (29 chars): too short + exact
        for (int i = 0; i < backing.Length; ++i) backing[i] = '#';
        if (dto.TryFormat(buf.Slice(2, 28), out n, "r".AsSpan(), null) || n != 0) return -4;
        if (!dto.TryFormat(buf.Slice(2, 29), out n, "R".AsSpan(), null) || n != 29) return -5;
        if (backing[1] != '#' || backing[31] != '#') return -6;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));

        // s (19 chars) & u (20 chars)
        if (dto.TryFormat(buf.Slice(2, 18), out n, "s".AsSpan(), null) || n != 0) return -7;
        if (!dto.TryFormat(buf.Slice(2, 19), out n, "s".AsSpan(), null) || n != 19) return -8;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));

        if (dto.TryFormat(buf.Slice(2, 19), out n, "u".AsSpan(), null) || n != 0) return -9;
        if (!dto.TryFormat(buf.Slice(2, 20), out n, "u".AsSpan(), null) || n != 20) return -10;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));

        // Empty format (default invariant G with offset = 26 chars) & custom with fractions + zzz + K
        if (!dto.TryFormat(buf.Slice(2, 32), out n, ReadOnlySpan<char>.Empty, null) || n != 26) return -11;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        if (!dto.TryFormat(buf.Slice(2, 64), out n, "yyyy/MM/dd HH:mm:ss.fff zzz (K)".AsSpan(), null)) return -12;
        h = unchecked(h * 31 + HashChars(buf.Slice(2, n)));
        return h;
    }

    public static int TryFormatUtf8(int x)
    {
        DateTimeOffset dto = Pick(x);
        byte[] backing = new byte[96];
        for (int i = 0; i < backing.Length; ++i) backing[i] = 0x5A;
        Span<byte> buf = backing;
        int h = 0;
        int n = 99;

        // O (33), R (29), s (19), u (20)
        if (dto.TryFormat(buf.Slice(2, 32), out n, "o".AsSpan(), null) || n != 0) return -1;
        if (!dto.TryFormat(buf.Slice(2, 33), out n, "O".AsSpan(), null) || n != 33) return -2;
        if (backing[1] != 0x5A || backing[35] != 0x5A) return -3;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        if (dto.TryFormat(buf.Slice(2, 28), out n, "R".AsSpan(), null) || n != 0) return -4;
        if (!dto.TryFormat(buf.Slice(2, 29), out n, "r".AsSpan(), null) || n != 29) return -5;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        if (!dto.TryFormat(buf.Slice(2, 19), out n, "s".AsSpan(), null) || n != 19) return -6;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        if (!dto.TryFormat(buf.Slice(2, 20), out n, "u".AsSpan(), null) || n != 20) return -7;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        // Empty format + custom UTF-8 with non-ASCII Rune + fractions + offset
        if (!dto.TryFormat(buf.Slice(2, 32), out n, ReadOnlySpan<char>.Empty, null) || n != 26) return -8;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        if (!dto.TryFormat(buf.Slice(2, 64), out n, "yyyy'\u5E74'MM'\u6708'dd'\u65E5' HH:mm:ss.FFF zzz".AsSpan(), null))
            return -9;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        if (!dto.TryFormat(buf.Slice(2, 64), out n, "dddd, dd MMMM yyyy gg HH:mm:ss zzz".AsSpan(), null))
            return -12;
        h = unchecked(h * 31 + HashBytes(buf.Slice(2, n)));

        // stackalloc Span<byte> + 2-byte UTF-8
        Span<byte> sb = stackalloc byte[64];
        for (int i = 0; i < sb.Length; ++i) sb[i] = 0x7E;
        if (!dto.TryFormat(sb.Slice(1, 48), out n, "yyyy'\u00E9'MM-dd HH:mm K".AsSpan(), null)) return -10;
        if (sb[0] != 0x7E || sb[1 + n] != 0x7E) return -11;
        h = unchecked(h * 31 + HashBytes(sb.Slice(1, n)));
        return h;
    }

    public static int CustomProviders(int x)
    {
        DateTimeOffset dto = Pick(x);
        var dtfi = new DateTimeFormatInfo();
        dtfi.ShortDatePattern = "yyyy.MM.dd";
        dtfi.LongTimePattern = "HH-mm-ss";
        dtfi.ShortTimePattern = "HH-mm";
        dtfi.DateSeparator = ".";
        dtfi.TimeSeparator = "-";
        dtfi.AMDesignator = "am";
        dtfi.PMDesignator = "pm";
        int h = Hash(dto.ToString(dtfi));
        h = unchecked(h * 31 + Hash(dto.ToString("g", dtfi)));
        h = unchecked(h * 31 + Hash(dto.ToString("G", dtfi)));
        h = unchecked(h * 31 + Hash(dto.ToString("hh:mm:ss tt yyyy/MM/dd zzz", dtfi)));
        h = unchecked(h * 31 + Hash(dto.ToString(DateTimeFormatInfo.InvariantInfo)));

        char[] cbuf = new char[64];
        if (!dto.TryFormat(cbuf, out int cn, "g".AsSpan(), dtfi)) return -1;
        h = unchecked(h * 31 + HashChars(cbuf.AsSpan(0, cn)));

        byte[] bbuf = new byte[64];
        if (!dto.TryFormat(bbuf, out int bn, "yyyy/MM/dd HH:mm tt".AsSpan(), dtfi)) return -2;
        h = unchecked(h * 31 + HashBytes(bbuf.AsSpan(0, bn)));

        GC.Collect();

        dtfi.DateSeparator = "\u30FB";
        dtfi.TimeSeparator = "\u00B7";
        dtfi.AMDesignator = "A";
        dtfi.PMDesignator = "P";
        if (!dto.TryFormat(bbuf, out bn, "yyyy/MM/dd hh:mm tt".AsSpan(), dtfi)) return -3;
        h = unchecked(h * 31 + HashBytes(bbuf.AsSpan(0, bn)));

        var ci = new CultureInfo("");
        ci.DateTimeFormat.ShortDatePattern = "dd-MM-yyyy";
        h = unchecked(h * 31 + Hash(dto.ToString(ci)));

        // Explicitly customized FullDateTimePattern + MonthGenitiveNames
        dtfi.FullDateTimePattern = "yyyy-MM-dd '@' HH:mm:ss zzz";
        h = unchecked(h * 31 + Hash(dto.ToString("F", dtfi)));
        return h;
    }

    public static int ConstrainedObjectToString(int x)
    {
        DateTimeOffset dto = Pick(x);
        int h = Hash(dto.ToString());
        // Static readonly DateTimeOffset fields (constant ldsflda receiver)
        h = unchecked(h * 31 + Hash(DateTimeOffset.UnixEpoch.ToString()));
        h = unchecked(h * 31 + Hash(DateTimeOffset.MinValue.ToString("O")));
        h = unchecked(h * 31 + Hash(DateTimeOffset.MaxValue.ToString("R")));
        return h;
    }

    public static int UnixTimeConversions(int x)
    {
        DateTimeOffset dto = Pick(x);
        long s = dto.ToUnixTimeSeconds();
        long ms = dto.ToUnixTimeMilliseconds();
        var fromS = DateTimeOffset.FromUnixTimeSeconds(s);
        var fromMs = DateTimeOffset.FromUnixTimeMilliseconds(ms);
        if (fromS.TotalOffsetMinutes != 0 || fromMs.TotalOffsetMinutes != 0) return -1;
        if (fromS.ToUnixTimeSeconds() != s || fromMs.ToUnixTimeMilliseconds() != ms) return -2;

        // Exact boundary round-trips (MinValue / MaxValue / UnixEpoch / pre-1970 sub-second negative floor!)
        var minS = DateTimeOffset.FromUnixTimeSeconds(-62135596800L);
        var maxS = DateTimeOffset.FromUnixTimeSeconds(253402300799L);
        var minMs = DateTimeOffset.FromUnixTimeMilliseconds(-62135596800000L);
        var maxMs = DateTimeOffset.FromUnixTimeMilliseconds(253402300799999L);
        if (minS != DateTimeOffset.MinValue || minMs != DateTimeOffset.MinValue) return -3;
        if (maxS.ToUnixTimeSeconds() != 253402300799L || maxMs.ToUnixTimeMilliseconds() != 253402300799999L) return -4;

        // Sub-second tick before epoch: UnixEpoch - 1 tick => seconds = -1, ms = -1!
        var beforeEpoch = new DateTimeOffset(DateTimeOffset.UnixEpoch.Ticks - 1L, TimeSpan.Zero);
        if (beforeEpoch.ToUnixTimeSeconds() != -1L || beforeEpoch.ToUnixTimeMilliseconds() != -1L) return -5;

        // Offset independence: same instant in +08:00 vs -05:30 produces identical Unix timestamps!
        var offPos = new TimeSpan(8L * 36000000000L);
        var mid = new DateTimeOffset(new DateTimeOffset(2024, 2, 29, 14, 35, 42, 123, offPos).Ticks + (x & 1023), offPos);
        var sameUtc = mid.ToOffset(new TimeSpan(-330L * 600000000L));
        if (sameUtc.ToUnixTimeSeconds() != mid.ToUnixTimeSeconds() ||
            sameUtc.ToUnixTimeMilliseconds() != mid.ToUnixTimeMilliseconds()) return -6;

        return unchecked((int)(s ^ (s >> 32) ^ ms ^ (ms >> 32) ^ fromS.Year ^ fromMs.Millisecond));
    }

    public static int InvalidFormatsAndUnixBounds(int x)
    {
        DateTimeOffset dto = Pick(x);
        string[] bads = { "U", "x", "Q", "yyyy 'unclosed", "yyyy \"unclosed", "yyyy\\", "yyyy %", "ffffffff" };
        int idx = x == 0 ? 0 : x == 1 ? 2 : x == -1 ? 4 : x == int.MinValue ? 5 : 6;
        char[] cbuf = new char[64];
        byte[] bbuf = new byte[64];
        int h = 0;
        for (int k = 0; k < 2; ++k)
        {
            string spec = bads[(idx + k) % bads.Length];
            try
            {
                _ = dto.ToString(spec, CultureInfo.InvariantCulture);
                return -1 - k;
            }
            catch (FormatException e)
            {
                h = unchecked(h * 31 + Hash(e.Message));
            }
            try
            {
                _ = dto.TryFormat(cbuf, out _, spec.AsSpan(), CultureInfo.InvariantCulture);
                return -10 - k;
            }
            catch (FormatException e)
            {
                h = unchecked(h * 31 + Hash(e.Message));
            }
            try
            {
                _ = dto.TryFormat(bbuf, out _, spec.AsSpan(), CultureInfo.InvariantCulture);
                return -20 - k;
            }
            catch (FormatException e)
            {
                h = unchecked(h * 31 + Hash(e.Message));
            }
        }

        // Out-of-range Unix timestamps: ArgumentOutOfRangeException with exact ParamName & Message!
        long badSec = x < 0 ? -62135596801L : 253402300800L;
        try
        {
            _ = DateTimeOffset.FromUnixTimeSeconds(badSec);
            return -30;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "seconds") return -31;
            h = unchecked(h * 31 + Hash(e.ParamName) + Hash(e.Message));
        }

        long badMs = x < 0 ? -62135596800001L : 253402300800000L;
        try
        {
            _ = DateTimeOffset.FromUnixTimeMilliseconds(badMs);
            return -40;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "milliseconds") return -41;
            h = unchecked(h * 31 + Hash(e.ParamName) + Hash(e.Message));
        }

        // Same-method recovery after FormatException and ArgumentOutOfRangeException unwinds
        h = unchecked(h * 31 + Hash(dto.ToString("O")));
        h = unchecked(h * 31 + (int)DateTimeOffset.FromUnixTimeSeconds(0).ToUnixTimeSeconds());
        return h;
    }

    public static int Control(int x)
    {
        var off = new TimeSpan(2L * 36000000000L);
        var dto = new DateTimeOffset(new DateTimeOffset(2024, 2, 29, 12, 0, 0, off).Ticks + (long)(x & 7) * 864000000000L, off);
        return dto.Year ^ dto.Month ^ dto.Day ^ dto.TotalOffsetMinutes;
    }
}
