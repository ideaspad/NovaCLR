using System;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Text;

public static class Entry
{
    private static TimeOnly Pick(int x)
    {
        switch ((uint)x % 8u)
        {
            case 0: return TimeOnly.MinValue;                                        // 00:00:00.0000000
            case 1: return TimeOnly.MaxValue;                                        // 23:59:59.9999999
            case 2: return new TimeOnly(1L);                                         // 00:00:00.0000001
            case 3: return new TimeOnly(0, 4, 3).Add(TimeSpan.FromTicks(1234000));   // 00:04:03.1234000
            case 4: return new TimeOnly(12, 0, 0);                                   // 12:00:00.0000000
            case 5: return new TimeOnly(13, 5, 9, 456, 789).Add(TimeSpan.FromTicks(3)); // 13:05:09.4567893
            case 6: return new TimeOnly(9, 8, 7, 10, 20);                            // 09:08:07.0100200
            default: return new TimeOnly(23, 59, 58, 123, 456);                      // 23:59:58.1234560
        }
    }

    private static int HashStr(string s)
    {
        unchecked
        {
            int h = 17;
            for (int i = 0; i < s.Length; ++i) h = h * 31 + s[i];
            return h ^ (s.Length * 131);
        }
    }

    private static int HashChars(ReadOnlySpan<char> s)
    {
        unchecked
        {
            int h = 17;
            for (int i = 0; i < s.Length; ++i) h = h * 31 + s[i];
            return h ^ (s.Length * 131);
        }
    }

    private static int HashBytes(ReadOnlySpan<byte> s)
    {
        unchecked
        {
            int h = 23;
            for (int i = 0; i < s.Length; ++i) h = h * 31 + s[i];
            return h ^ (s.Length * 137);
        }
    }

    private static bool EqualsUtf8(string expected, ReadOnlySpan<byte> actual)
    {
        byte[] bytes = Encoding.UTF8.GetBytes(expected);
        if (bytes.Length != actual.Length) return false;
        for (int i = 0; i < bytes.Length; ++i)
            if (bytes[i] != actual[i]) return false;
        return true;
    }

    public static int StandardO(int x)
    {
        var t = Pick(x);
        string upper = t.ToString("O");
        string lower = t.ToString("o");
        string inv = t.ToString("O", CultureInfo.InvariantCulture);
        if (upper.Length != 16 || upper != lower || upper != inv) return -1;

        var cbuf = new char[20];
        var bbuf = new byte[20];
        for (int i = 0; i < 20; ++i) { cbuf[i] = '#'; bbuf[i] = 0xAA; }

        if (!t.TryFormat(cbuf.AsSpan(2, 16), out int cn, "O".AsSpan(), null) || cn != 16) return -2;
        if (cbuf[0] != '#' || cbuf[1] != '#' || cbuf[18] != '#' || cbuf[19] != '#') return -3;
        if (HashChars(cbuf.AsSpan(2, cn)) != HashStr(upper)) return -4;

        if (!t.TryFormat(bbuf.AsSpan(2, 16), out int bn, "o".AsSpan(), CultureInfo.InvariantCulture) || bn != 16) return -5;
        if (bbuf[0] != 0xAA || bbuf[1] != 0xAA || bbuf[18] != 0xAA || bbuf[19] != 0xAA) return -6;
        if (!EqualsUtf8(upper, bbuf.AsSpan(2, bn))) return -7;

        // Also check boundary endpoints explicitly regardless of x
        if (TimeOnly.MinValue.ToString("O") != "00:00:00.0000000") return -8;
        if (TimeOnly.MaxValue.ToString("O") != "23:59:59.9999999") return -9;
        if (new TimeOnly(1L).ToString("o") != "00:00:00.0000001") return -10;
        return unchecked(HashStr(upper) ^ HashBytes(bbuf.AsSpan(2, bn)) ^ x);
    }

    public static int StandardR(int x)
    {
        var t = Pick(x);
        string upper = t.ToString("R");
        string lower = t.ToString("r");
        string inv = t.ToString("R", CultureInfo.InvariantCulture);
        if (upper.Length != 8 || upper != lower || upper != inv) return -1;

        var cbuf = new char[12];
        var bbuf = new byte[12];
        for (int i = 0; i < 12; ++i) { cbuf[i] = '@'; bbuf[i] = 0x55; }

        if (!t.TryFormat(cbuf.AsSpan(2, 8), out int cn, "R".AsSpan(), null) || cn != 8) return -2;
        if (cbuf[0] != '@' || cbuf[1] != '@' || cbuf[10] != '@' || cbuf[11] != '@') return -3;
        if (HashChars(cbuf.AsSpan(2, cn)) != HashStr(upper)) return -4;

        if (!t.TryFormat(bbuf.AsSpan(2, 8), out int bn, "r".AsSpan(), CultureInfo.InvariantCulture) || bn != 8) return -5;
        if (bbuf[0] != 0x55 || bbuf[1] != 0x55 || bbuf[10] != 0x55 || bbuf[11] != 0x55) return -6;
        if (!EqualsUtf8(upper, bbuf.AsSpan(2, bn))) return -7;

        if (TimeOnly.MinValue.ToString("R") != "00:00:00") return -8;
        if (TimeOnly.MaxValue.ToString("R") != "23:59:59") return -9;
        return unchecked(HashStr(upper) ^ HashBytes(bbuf.AsSpan(2, bn)) ^ x);
    }

    public static int StandardShortLong(int x)
    {
        var t = Pick(x);
        string s0 = t.ToString();
        string sShort = t.ToShortTimeString();
        string sNull = t.ToString((string)null);
        string sEmpty = t.ToString("");
        string sInv = t.ToString(CultureInfo.InvariantCulture);
        string st = t.ToString("t");
        string stInv = t.ToString("t", CultureInfo.InvariantCulture);
        if (s0 != sShort || s0 != sNull || s0 != sEmpty || s0 != sInv || s0 != st || s0 != stInv) return -1;

        string sLong = t.ToLongTimeString();
        string sT = t.ToString("T");
        string sTInv = t.ToString("T", CultureInfo.InvariantCulture);
        if (sLong != sT || sLong != sTInv) return -2;

        var cbuf = new char[16];
        var bbuf = new byte[16];
        if (!t.TryFormat(cbuf, out int cn0, ReadOnlySpan<char>.Empty, null) || HashChars(cbuf.AsSpan(0, cn0)) != HashStr(s0)) return -3;
        if (!t.TryFormat(bbuf, out int bn0, ReadOnlySpan<char>.Empty, CultureInfo.InvariantCulture) || !EqualsUtf8(s0, bbuf.AsSpan(0, bn0))) return -4;
        if (!t.TryFormat(cbuf, out int cnT, "T".AsSpan(), null) || HashChars(cbuf.AsSpan(0, cnT)) != HashStr(sLong)) return -5;
        if (!t.TryFormat(bbuf, out int bnT, "T".AsSpan(), null) || !EqualsUtf8(sLong, bbuf.AsSpan(0, bnT))) return -6;
        if (!t.TryFormat(cbuf, out int cnt, "t".AsSpan(), null) || HashChars(cbuf.AsSpan(0, cnt)) != HashStr(s0)) return -7;
        if (!t.TryFormat(bbuf, out int bnt, "t".AsSpan(), null) || !EqualsUtf8(s0, bbuf.AsSpan(0, bnt))) return -8;

        return unchecked(HashStr(s0) * 17 ^ HashStr(sLong) ^ (cn0 * 3 + cnT * 7) ^ x);
    }

    public static int CustomSpecifiers(int x)
    {
        var t = Pick(x);
        string[] fmts =
        {
            "H:m:s",
            "HH:mm:ss",
            "h:m:s t",
            "hh:mm:ss tt",
            "HHH:mmm:sss",
            "HH:mm:ss.f",
            "HH:mm:ss.ff",
            "HH:mm:ss.fff",
            "HH:mm:ss.ffff",
            "HH:mm:ss.fffff",
            "HH:mm:ss.ffffff",
            "HH:mm:ss.fffffff",
            "H:m:s.F",
            "H:m:s.FFF",
            "H:m:s.FFFFFFF",
        };
        var cbuf = new char[64];
        var bbuf = new byte[64];
        int acc = 0;
        for (int i = 0; i < fmts.Length; ++i)
        {
            string f = fmts[i];
            string s = t.ToString(f, CultureInfo.InvariantCulture);
            if (!t.TryFormat(cbuf, out int cn, f.AsSpan(), CultureInfo.InvariantCulture)) return -(i + 1);
            if (HashChars(cbuf.AsSpan(0, cn)) != HashStr(s)) return -(100 + i);
            if (!t.TryFormat(bbuf, out int bn, f.AsSpan(), CultureInfo.InvariantCulture)) return -(200 + i);
            if (!EqualsUtf8(s, bbuf.AsSpan(0, bn))) return -(300 + i);
            acc = unchecked(acc * 33 ^ HashStr(s) ^ (cn + bn * 3));
        }
        // Verify exact midnight/noon 12-hour clock and trailing-zero stripping
        if (new TimeOnly(0, 5, 6).ToString("h:mm tt", CultureInfo.InvariantCulture) != "12:05 AM") return -401;
        if (new TimeOnly(12, 5, 6).ToString("h:mm tt", CultureInfo.InvariantCulture) != "12:05 PM") return -402;
        if (new TimeOnly(13, 5, 6).ToString("hh:mm t", CultureInfo.InvariantCulture) != "01:05 P") return -403;
        if (new TimeOnly(0, 4, 3).ToString("H:m:s.FFF", CultureInfo.InvariantCulture) != "0:4:3") return -404;
        if (new TimeOnly(0, 4, 3).Add(TimeSpan.FromTicks(1200000)).ToString("H:m:s.FFF", CultureInfo.InvariantCulture) != "0:4:3.12") return -405;
        return acc ^ x;
    }

    public static int CustomLiteralsAndEscapes(int x)
    {
        var t = Pick(x);
        string[] fmts =
        {
            "HH'd/My'mm\"kz\"ss",
            "HH\\:mm\\d\\M\\y\\k\\z\\/ss",
            "%H",
            "%h",
            "%m",
            "%s",
            "%f",
            "%F",
            "%t",
            "%:",
            "%g",
            "%K",
            "HH:mm K",
            "HH:mm g",
            "HH\u00B7mm\u2014ss",
            "HH'\u6642'mm'\u5206'",
        };
        var cbuf = new char[64];
        var bbuf = new byte[128];
        int acc = 0;
        for (int i = 0; i < fmts.Length; ++i)
        {
            string f = fmts[i];
            string s = t.ToString(f, CultureInfo.InvariantCulture);
            if (!t.TryFormat(cbuf, out int cn, f.AsSpan(), CultureInfo.InvariantCulture)) return -(i + 1);
            if (HashChars(cbuf.AsSpan(0, cn)) != HashStr(s)) return -(100 + i);
            if (!t.TryFormat(bbuf, out int bn, f.AsSpan(), CultureInfo.InvariantCulture)) return -(200 + i);
            if (!EqualsUtf8(s, bbuf.AsSpan(0, bn))) return -(300 + i);
            acc = unchecked(acc * 29 ^ HashStr(s) ^ bn);
        }
        return acc ^ x;
    }

    public static int TryFormatShortBuffers(int x)
    {
        var t = Pick(x);
        var cbuf = new char[20];
        var bbuf = new byte[20];
        for (int i = 0; i < 20; ++i) { cbuf[i] = 'Z'; bbuf[i] = 0xCC; }

        // "O" needs 16: short lengths 0, 1, 15 must return false, written=0, and NEVER touch sentinel bytes/chars
        int[] oLens = { 0, 1, 7, 15 };
        for (int k = 0; k < oLens.Length; ++k)
        {
            int len = oLens[k];
            int cw = 777;
            if (t.TryFormat(cbuf.AsSpan(2, len), out cw, "O".AsSpan(), null) || cw != 0) return -(1 + k);
            int bw = 888;
            if (t.TryFormat(bbuf.AsSpan(2, len), out bw, "O".AsSpan(), null) || bw != 0) return -(11 + k);
        }
        for (int i = 0; i < 20; ++i)
            if (cbuf[i] != 'Z' || bbuf[i] != 0xCC) return -20;

        // "R" needs 8: short lengths 0, 1, 7 must return false, written=0, and NEVER touch sentinel
        int[] rLens = { 0, 1, 7 };
        for (int k = 0; k < rLens.Length; ++k)
        {
            int len = rLens[k];
            int cw = 555;
            if (t.TryFormat(cbuf.AsSpan(3, len), out cw, "R".AsSpan(), null) || cw != 0) return -(21 + k);
            int bw = 666;
            if (t.TryFormat(bbuf.AsSpan(3, len), out bw, "R".AsSpan(), null) || bw != 0) return -(31 + k);
        }
        for (int i = 0; i < 20; ++i)
            if (cbuf[i] != 'Z' || bbuf[i] != 0xCC) return -40;

        // "t" (len 5), "T" (len 8), custom "HH:mm:ss.fffffff" (len 16) with empty (0) and short buffers
        int w1 = 999;
        if (t.TryFormat(cbuf.AsSpan(0, 0), out w1, "t".AsSpan(), null) || w1 != 0) return -41;
        if (cbuf[0] != 'Z') return -42;
        int w2 = 999;
        if (t.TryFormat(bbuf.AsSpan(0, 0), out w2, "T".AsSpan(), null) || w2 != 0) return -43;
        if (bbuf[0] != 0xCC) return -44;

        // Short non-empty buffer for "t" / "T" / custom: verify false + written=0 + out-of-slice sentinels untouched
        int w3 = 999;
        if (t.TryFormat(cbuf.AsSpan(2, 4), out w3, "t".AsSpan(), null) || w3 != 0) return -45;
        if (cbuf[0] != 'Z' || cbuf[1] != 'Z' || cbuf[6] != 'Z') return -46;
        int w4 = 999;
        if (t.TryFormat(bbuf.AsSpan(2, 7), out w4, "T".AsSpan(), null) || w4 != 0) return -47;
        if (bbuf[0] != 0xCC || bbuf[1] != 0xCC || bbuf[9] != 0xCC) return -48;
        int w5 = 999;
        if (t.TryFormat(cbuf.AsSpan(2, 15), out w5, "HH:mm:ss.fffffff".AsSpan(), null) || w5 != 0) return -49;
        if (cbuf[0] != 'Z' || cbuf[1] != 'Z' || cbuf[17] != 'Z') return -50;

        // Exact fit after failures must succeed cleanly
        if (!t.TryFormat(cbuf.AsSpan(2, 16), out int okc, "O".AsSpan(), null) || okc != 16) return -51;
        if (cbuf[1] != 'Z' || cbuf[18] != 'Z') return -52;
        if (!t.TryFormat(bbuf.AsSpan(2, 8), out int okb, "R".AsSpan(), null) || okb != 8) return -53;
        if (bbuf[1] != 0xCC || bbuf[10] != 0xCC) return -54;

        return unchecked(HashChars(cbuf.AsSpan(2, 16)) ^ HashBytes(bbuf.AsSpan(2, 8)) ^ x);
    }

    public static int InvalidFormatsThrow(int x)
    {
        var t = Pick(x);
        string[] badSingle = { "d", "D", "f", "F", "g", "G", "m", "M", "s", "u", "U", "y", "Y", "x" };
        string[] badCustom = { "HH:mm dd", "HH:mm MM", "HH:mm yyyy", "HH/mm", "HH:mm z", "HH:mm k", "HH:mm \\", "HH'unclosed", "HH\"unclosed", "HH%%mm", "HH:mm%" };
        var cbuf = new char[32];
        var bbuf = new byte[32];
        for (int i = 0; i < 32; ++i) { cbuf[i] = 'Q'; bbuf[i] = 0x77; }

        int caught = 0;
        for (int i = 0; i < badSingle.Length; ++i)
        {
            string f = badSingle[i];
            try { _ = t.ToString(f); return -(1 + i); }
            catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537) || string.IsNullOrEmpty(e.Message)) return -(100 + i); ++caught; }

            try { _ = t.TryFormat(cbuf, out _, f.AsSpan(), null); return -(200 + i); }
            catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -(300 + i); ++caught; }

            try { _ = t.TryFormat(bbuf, out _, f.AsSpan(), null); return -(400 + i); }
            catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -(500 + i); ++caught; }
        }
        // Single-char bad specifiers must not have touched destination spans
        for (int i = 0; i < 32; ++i)
            if (cbuf[i] != 'Q' || bbuf[i] != 0x77) return -599;

        for (int i = 0; i < badCustom.Length; ++i)
        {
            string f = badCustom[i];
            try { _ = t.ToString(f); return -(600 + i); }
            catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537) || string.IsNullOrEmpty(e.Message)) return -(700 + i); ++caught; }

            try { _ = t.TryFormat(cbuf, out _, f.AsSpan(), null); return -(800 + i); }
            catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -(900 + i); ++caught; }

            try { _ = t.TryFormat(bbuf, out _, f.AsSpan(), null); return -(1000 + i); }
            catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -(1100 + i); ++caught; }
        }
        // Recovery after FormatException throws
        string ok = t.ToString("O");
        return unchecked(caught * 31 ^ HashStr(ok) ^ x);
    }

    public static int CustomProvider(int x)
    {
        var t = Pick(x);
        var dtfi = (DateTimeFormatInfo)DateTimeFormatInfo.InvariantInfo.Clone();
        dtfi.TimeSeparator = ".";
        dtfi.ShortTimePattern = "h:mm tt";
        dtfi.LongTimePattern = "hh:mm:ss tt";
        dtfi.AMDesignator = "am";
        dtfi.PMDesignator = "pm";

        string st = t.ToString(dtfi);
        string st2 = t.ToString("t", dtfi);
        string sT = t.ToString("T", dtfi);
        string sc = t.ToString("hh:mm:ss tt", dtfi);
        string sO = t.ToString("O", dtfi); // "O" ignores provider
        string sR = t.ToString("R", dtfi); // "R" ignores provider
        if (st != st2 || sT != sc) return -1;
        if (sO != t.ToString("O") || sR != t.ToString("R")) return -2;

        var cbuf = new char[32];
        var bbuf = new byte[32];
        if (!t.TryFormat(cbuf, out int cn1, "t".AsSpan(), dtfi) || HashChars(cbuf.AsSpan(0, cn1)) != HashStr(st)) return -3;
        if (!t.TryFormat(bbuf, out int bn1, "t".AsSpan(), dtfi) || !EqualsUtf8(st, bbuf.AsSpan(0, bn1))) return -4;
        if (!t.TryFormat(cbuf, out int cn2, "T".AsSpan(), dtfi) || HashChars(cbuf.AsSpan(0, cn2)) != HashStr(sT)) return -5;
        if (!t.TryFormat(bbuf, out int bn2, "T".AsSpan(), dtfi) || !EqualsUtf8(sT, bbuf.AsSpan(0, bn2))) return -6;
        if (!t.TryFormat(cbuf, out int cn3, "hh:mm:ss tt".AsSpan(), dtfi) || HashChars(cbuf.AsSpan(0, cn3)) != HashStr(sc)) return -7;
        if (!t.TryFormat(bbuf, out int bn3, "hh:mm:ss tt".AsSpan(), dtfi) || !EqualsUtf8(sc, bbuf.AsSpan(0, bn3))) return -8;

        return unchecked(HashStr(st) * 19 ^ HashStr(sT) ^ HashStr(sO) ^ x);
    }

    public static int ConstrainedInterfaces(int x)
    {
        var t = Pick(x);
        var dtfi = (DateTimeFormatInfo)DateTimeFormatInfo.InvariantInfo.Clone();
        dtfi.TimeSeparator = "-";
        dtfi.ShortTimePattern = "h:mm tt";
        dtfi.LongTimePattern = "hh:mm:ss tt";
        dtfi.AMDesignator = "am";
        dtfi.PMDesignator = "pm";

        // 1. Constrained Object.ToString() on TimeOnly (Roslyn emits constrained. TimeOnly callvirt Object::ToString)
        string sConstrained = t.ToString();
        if (sConstrained != t.ToShortTimeString()) return -1;

        // 2. Boxed Object.ToString()
        object obj = t;
        string sObj = obj.ToString();
        if (sObj != sConstrained) return -2;

        // 3. Boxed IFormattable.ToString(string, IFormatProvider)
        string sO = ((IFormattable)t).ToString("O", null);
        string sT = ((IFormattable)t).ToString("T", CultureInfo.InvariantCulture);
        string sDt = ((IFormattable)t).ToString("t", dtfi);
        if (sO != t.ToString("O") || sT != t.ToLongTimeString() || sDt != t.ToString("t", dtfi)) return -3;

        // 4. Boxed ISpanFormattable.TryFormat(Span<char>, ...)
        ISpanFormattable sf = t;
        var cbuf = new char[32];
        var bbuf = new byte[32];
        if (!sf.TryFormat(cbuf, out int cn, "O".AsSpan(), null) || HashChars(cbuf.AsSpan(0, cn)) != HashStr(sO)) return -4;
        if (!sf.TryFormat(cbuf, out int cnDt, "t".AsSpan(), dtfi) || HashChars(cbuf.AsSpan(0, cnDt)) != HashStr(sDt)) return -5;
        if (sf.TryFormat(cbuf.AsSpan(0, 5), out int shortN, "O".AsSpan(), null) || shortN != 0) return -6;

        // 5. Boxed IUtf8SpanFormattable.TryFormat(Span<byte>, ...)
        IUtf8SpanFormattable uf = t;
        if (!uf.TryFormat(bbuf, out int bn, "R".AsSpan(), null) || !EqualsUtf8(t.ToString("R"), bbuf.AsSpan(0, bn))) return -7;
        if (!uf.TryFormat(bbuf, out int bnDt, "T".AsSpan(), dtfi) || !EqualsUtf8(t.ToString("T", dtfi), bbuf.AsSpan(0, bnDt))) return -8;
        if (uf.TryFormat(bbuf.AsSpan(0, 5), out int shortB, "R".AsSpan(), null) || shortB != 0) return -9;

        // 6. FormatException via boxed interface dispatch
        int caught = 0;
        try { _ = ((IFormattable)t).ToString("HH/mm", null); return -10; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -11; ++caught; }
        try { _ = sf.TryFormat(cbuf, out _, "d".AsSpan(), null); return -12; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -13; ++caught; }
        try { _ = uf.TryFormat(bbuf, out _, "d".AsSpan(), null); return -14; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -15; ++caught; }
        if (caught != 3) return -16;

        return unchecked(HashStr(sConstrained) ^ HashStr(sObj) ^ HashStr(sO) ^ HashStr(sT) ^ HashStr(sDt) ^ cn ^ bn ^ x);
    }

    public static int LongCustomGrow(int x)
    {
        var t = Pick(x);
        // > 256 output chars forces ValueListBuilder<TChar>.Grow in both Format (stackalloc 256) and TryFormat
        string prefix = new string('a', 140);
        string suffix = new string('b', 140);
        string fmt = "'" + prefix + "'HH:mm:ss.fffffff'" + suffix + "'";
        string s = t.ToString(fmt, CultureInfo.InvariantCulture);
        if (s.Length != 140 + 16 + 140) return -1;
        var cbuf = new char[320];
        var bbuf = new byte[320];
        if (!t.TryFormat(cbuf, out int cn, fmt.AsSpan(), CultureInfo.InvariantCulture) || cn != s.Length) return -2;
        if (HashChars(cbuf.AsSpan(0, cn)) != HashStr(s)) return -3;
        if (!t.TryFormat(bbuf, out int bn, fmt.AsSpan(), CultureInfo.InvariantCulture) || bn != s.Length) return -4;
        if (!EqualsUtf8(s, bbuf.AsSpan(0, bn))) return -5;
        // Short buffer when grown must fail cleanly
        if (t.TryFormat(cbuf.AsSpan(0, 100), out int sn, fmt.AsSpan(), CultureInfo.InvariantCulture) || sn != 0) return -6;
        return unchecked(HashStr(s) ^ cn ^ x);
    }

    private sealed class Holder
    {
        public string Text;
        public object Boxed;
        public int Tag;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Released(WeakReference weak)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        return !weak.IsAlive;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference FormatAndDropHolder(TimeOnly t, out int hash)
    {
        var cbuf = new char[32];
        var bbuf = new byte[32];
        object boxed = t;
        var h = new Holder
        {
            Text = t.ToString("O"),
            Boxed = boxed,
            Tag = 42,
        };
        string keepCustom = t.ToString("HH:mm:ss.fffffff", CultureInfo.InvariantCulture);
        bool okC = t.TryFormat(cbuf, out int cn, "O".AsSpan(), null);
        bool okB = t.TryFormat(bbuf, out int bn, "R".AsSpan(), null);
        string boxedT = ((IFormattable)t).ToString("T", null);
        string boxedS = boxed.ToString();
        // Trigger FormatException unwind while live references are on stack
        int bad = 0;
        try { _ = t.ToString("HH/mm"); } catch (FormatException) { bad = 1; }
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (!okC || !okB || cn != 16 || bn != 8 || bad != 1 || h.Tag != 42 || h.Text != keepCustom ||
            boxedT != t.ToLongTimeString() || boxedS != boxed.ToString() || (TimeOnly)h.Boxed != t)
        {
            hash = -1;
            return null;
        }
        hash = unchecked(HashStr(h.Text) ^ HashStr(boxedT) ^ HashStr(boxedS) ^ HashChars(cbuf.AsSpan(0, cn)) ^ HashBytes(bbuf.AsSpan(0, bn)));
        return new WeakReference(h);
    }

    public static int GcRootsAndUnwind(int x)
    {
        var t = Pick(x);
        var weak = FormatAndDropHolder(t, out int h1);
        if (weak == null || h1 == -1) return -1;
        if (!Released(weak)) return -2;
        // Post-GC formatting must continue working cleanly
        string after = t.ToString("O");
        return unchecked(h1 ^ HashStr(after) ^ x);
    }

    public static int Control(int x) => unchecked(x * 3 + 7);
}
