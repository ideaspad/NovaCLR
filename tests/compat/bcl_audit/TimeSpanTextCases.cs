using System;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Text;

public static class Entry
{
    private static TimeSpan Pick(int x)
    {
        switch ((uint)x % 8u)
        {
            case 0: return TimeSpan.Zero;                                             // 00:00:00
            case 1: return TimeSpan.MinValue;                                         // -10675199.02:48:05.4775808
            case 2: return TimeSpan.MaxValue;                                         // 10675199.02:48:05.4775807
            case 3: return TimeSpan.FromTicks(-1L);                                   // -00:00:00.0000001
            case 4: return new TimeSpan(1, 2, 3, 4, 567);                             // 1.02:03:04.5670000
            case 5: return new TimeSpan(-3, -14, -5, -9, -456).Add(TimeSpan.FromTicks(-7893)); // -3.14:05:09.4567893
            case 6: return new TimeSpan(0, 9, 8, 7, 10).Add(TimeSpan.FromTicks(200)); // 09:08:07.0100200
            default: return new TimeSpan(42, 23, 59, 58, 120);                        // 42.23:59:58.1200000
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

    private static int HashTicks(long ticks) => unchecked((int)(ticks ^ (ticks >> 32)));

    public static int StandardC(int x)
    {
        var ts = Pick(x);
        string s0 = ts.ToString();
        string sNull = ts.ToString((string)null);
        string sEmpty = ts.ToString("");
        string sc = ts.ToString("c");
        string st = ts.ToString("t");
        string sT = ts.ToString("T");
        string sInv = ts.ToString("c", CultureInfo.InvariantCulture);
        if (s0 != sNull || s0 != sEmpty || s0 != sc || s0 != st || s0 != sT || s0 != sInv) return -1;

        var cbuf = new char[40];
        var bbuf = new byte[40];
        for (int i = 0; i < 40; ++i) { cbuf[i] = '#'; bbuf[i] = 0xAA; }

        if (!ts.TryFormat(cbuf.AsSpan(2, 32), out int cn, ReadOnlySpan<char>.Empty, null)) return -2;
        if (cbuf[0] != '#' || cbuf[1] != '#' || cbuf[34] != '#' || cbuf[35] != '#') return -3;
        if (HashChars(cbuf.AsSpan(2, cn)) != HashStr(s0)) return -4;

        if (!ts.TryFormat(bbuf.AsSpan(2, 32), out int bn, "c".AsSpan(), CultureInfo.InvariantCulture)) return -5;
        if (bbuf[0] != 0xAA || bbuf[1] != 0xAA || bbuf[34] != 0xAA || bbuf[35] != 0xAA) return -6;
        if (!EqualsUtf8(s0, bbuf.AsSpan(2, bn))) return -7;

        if (!ts.TryFormat(cbuf.AsSpan(2, 32), out int cnt, "t".AsSpan(), null) || HashChars(cbuf.AsSpan(2, cnt)) != HashStr(s0)) return -8;
        if (!ts.TryFormat(bbuf.AsSpan(2, 32), out int bnT, "T".AsSpan(), null) || !EqualsUtf8(s0, bbuf.AsSpan(2, bnT))) return -9;

        if (TimeSpan.Zero.ToString() != "00:00:00") return -10;
        if (TimeSpan.MinValue.ToString("c") != "-10675199.02:48:05.4775808") return -11;
        if (TimeSpan.MaxValue.ToString("c") != "10675199.02:48:05.4775807") return -12;
        if (TimeSpan.FromTicks(-1L).ToString("c") != "-00:00:00.0000001") return -13;

        return unchecked(HashStr(s0) ^ HashBytes(bbuf.AsSpan(2, bn)) ^ (cn * 13) ^ x);
    }

    public static int StandardGeneral(int x)
    {
        var ts = Pick(x);
        string sg = ts.ToString("g", CultureInfo.InvariantCulture);
        string sg0 = ts.ToString("g");
        string sG = ts.ToString("G", CultureInfo.InvariantCulture);
        string sG0 = ts.ToString("G");
        if (sg != sg0 || sG != sG0) return -1;

        var cbuf = new char[40];
        var bbuf = new byte[40];
        if (!ts.TryFormat(cbuf, out int cng, "g".AsSpan(), CultureInfo.InvariantCulture) || HashChars(cbuf.AsSpan(0, cng)) != HashStr(sg)) return -2;
        if (!ts.TryFormat(bbuf, out int bng, "g".AsSpan(), CultureInfo.InvariantCulture) || !EqualsUtf8(sg, bbuf.AsSpan(0, bng))) return -3;
        if (!ts.TryFormat(cbuf, out int cnG, "G".AsSpan(), CultureInfo.InvariantCulture) || HashChars(cbuf.AsSpan(0, cnG)) != HashStr(sG)) return -4;
        if (!ts.TryFormat(bbuf, out int bnG, "G".AsSpan(), CultureInfo.InvariantCulture) || !EqualsUtf8(sG, bbuf.AsSpan(0, bnG))) return -5;

        if (TimeSpan.Zero.ToString("g", CultureInfo.InvariantCulture) != "0:00:00") return -6;
        if (TimeSpan.Zero.ToString("G", CultureInfo.InvariantCulture) != "0:00:00:00.0000000") return -7;
        if (TimeSpan.MinValue.ToString("G", CultureInfo.InvariantCulture) != "-10675199:02:48:05.4775808") return -8;
        if (TimeSpan.MaxValue.ToString("g", CultureInfo.InvariantCulture) != "10675199:2:48:05.4775807") return -9;
        if (new TimeSpan(0, 1, 2, 3, 120).ToString("g", CultureInfo.InvariantCulture) != "1:02:03.12") return -10;

        return unchecked(HashStr(sg) * 31 ^ HashStr(sG) ^ (cng + cnG * 7) ^ x);
    }

    public static int CustomFormatsAndEscapes(int x)
    {
        var ts = Pick(x);
        string[] fmts =
        {
            "d\\.hh\\:mm\\:ss",
            "dd\\.hh\\:mm\\:ss\\.fff",
            "dddddddd\\:hh\\:mm\\:ss\\.fffffff",
            "h\\:m\\:s\\.F",
            "h\\:m\\:s\\.FFF",
            "h\\:m\\:s\\.FFFFFFF",
            "d' days 'hh\" hrs \"mm\\:ss",
            "%d",
            "%h",
            "%m",
            "%s",
            "%f",
            "%F",
            "dd'\\''hh\"\\\"\"mm",
            "hh'\u00B7'mm'\u2014'ss'\u6642'",
        };
        var cbuf = new char[64];
        var bbuf = new byte[128];
        int acc = 0;
        for (int i = 0; i < fmts.Length; ++i)
        {
            string f = fmts[i];
            string s = ts.ToString(f, CultureInfo.InvariantCulture);
            if (!ts.TryFormat(cbuf, out int cn, f.AsSpan(), CultureInfo.InvariantCulture)) return -(i + 1);
            if (HashChars(cbuf.AsSpan(0, cn)) != HashStr(s)) return -(100 + i);
            if (!ts.TryFormat(bbuf, out int bn, f.AsSpan(), CultureInfo.InvariantCulture)) return -(200 + i);
            if (!EqualsUtf8(s, bbuf.AsSpan(0, bn))) return -(300 + i);
            acc = unchecked(acc * 33 ^ HashStr(s) ^ bn);
        }
        // Negative TimeSpan ignores sign in custom formats (standard .NET semantics)
        if (TimeSpan.FromHours(-3).ToString("hh\\:mm", CultureInfo.InvariantCulture) != "03:00") return -401;
        return acc ^ x;
    }

    public static int LongCustomGrow(int x)
    {
        var ts = Pick(x);
        string prefix = new string('p', 140);
        string suffix = new string('q', 140);
        string fmt = "'" + prefix + "'dd\\:hh\\:mm\\:ss\\.fffffff'" + suffix + "'";
        string s = ts.ToString(fmt, CultureInfo.InvariantCulture);
        if (s.Length < 290) return -1;
        var cbuf = new char[340];
        var bbuf = new byte[340];
        if (!ts.TryFormat(cbuf, out int cn, fmt.AsSpan(), CultureInfo.InvariantCulture) || cn != s.Length) return -2;
        if (HashChars(cbuf.AsSpan(0, cn)) != HashStr(s)) return -3;
        if (!ts.TryFormat(bbuf, out int bn, fmt.AsSpan(), CultureInfo.InvariantCulture) || bn != s.Length) return -4;
        if (!EqualsUtf8(s, bbuf.AsSpan(0, bn))) return -5;
        if (ts.TryFormat(cbuf.AsSpan(0, 100), out int sn, fmt.AsSpan(), CultureInfo.InvariantCulture) || sn != 0) return -6;
        if (ts.TryFormat(bbuf.AsSpan(0, 100), out int sb, fmt.AsSpan(), CultureInfo.InvariantCulture) || sb != 0) return -7;
        return unchecked(HashStr(s) ^ cn ^ x);
    }

    public static int TryFormatShortBuffers(int x)
    {
        var ts = Pick(x);
        string sc = ts.ToString("c");
        string sg = ts.ToString("g", CultureInfo.InvariantCulture);
        string sG = ts.ToString("G", CultureInfo.InvariantCulture);
        var cbuf = new char[40];
        var bbuf = new byte[40];
        for (int i = 0; i < 40; ++i) { cbuf[i] = 'Z'; bbuf[i] = 0xCC; }

        int[] lens = { 0, 1, sc.Length - 1 };
        for (int k = 0; k < lens.Length; ++k)
        {
            int cw = 777;
            if (ts.TryFormat(cbuf.AsSpan(2, lens[k]), out cw, "c".AsSpan(), null) || cw != 0) return -(1 + k);
            int bw = 888;
            if (ts.TryFormat(bbuf.AsSpan(2, lens[k]), out bw, "c".AsSpan(), null) || bw != 0) return -(11 + k);
        }
        if (ts.TryFormat(cbuf.AsSpan(2, sg.Length - 1), out int w1, "g".AsSpan(), CultureInfo.InvariantCulture) || w1 != 0) return -21;
        if (ts.TryFormat(bbuf.AsSpan(2, sg.Length - 1), out int w2, "g".AsSpan(), CultureInfo.InvariantCulture) || w2 != 0) return -22;
        if (ts.TryFormat(cbuf.AsSpan(2, sG.Length - 1), out int w3, "G".AsSpan(), CultureInfo.InvariantCulture) || w3 != 0) return -23;
        if (ts.TryFormat(bbuf.AsSpan(2, sG.Length - 1), out int w4, "G".AsSpan(), CultureInfo.InvariantCulture) || w4 != 0) return -24;
        if (ts.TryFormat(cbuf.AsSpan(2, 4), out int w5, "hh\\:mm\\:ss".AsSpan(), CultureInfo.InvariantCulture) || w5 != 0) return -25;
        if (ts.TryFormat(bbuf.AsSpan(2, 4), out int w6, "hh\\:mm\\:ss".AsSpan(), CultureInfo.InvariantCulture) || w6 != 0) return -26;

        // Out-of-slice sentinels untouched
        if (cbuf[0] != 'Z' || cbuf[1] != 'Z' || cbuf[39] != 'Z') return -30;
        if (bbuf[0] != 0xCC || bbuf[1] != 0xCC || bbuf[39] != 0xCC) return -31;

        // Exact fit after short failures succeeds cleanly
        if (!ts.TryFormat(cbuf.AsSpan(2, sc.Length), out int okc, "c".AsSpan(), null) || okc != sc.Length) return -32;
        if (cbuf[1] != 'Z' || cbuf[2 + sc.Length] != 'Z') return -33;
        if (!ts.TryFormat(bbuf.AsSpan(2, sG.Length), out int okb, "G".AsSpan(), CultureInfo.InvariantCulture) || okb != sG.Length) return -34;
        if (bbuf[1] != 0xCC || bbuf[2 + sG.Length] != 0xCC) return -35;

        return unchecked(HashChars(cbuf.AsSpan(2, okc)) ^ HashBytes(bbuf.AsSpan(2, okb)) ^ x);
    }

    public static int FormatErrorsAndUnwind(int x)
    {
        var ts = Pick(x);
        string[] bad =
        {
            "x", "O", "R", "d", "h", "m", "s", "f", "F",
            "hh:mm", "dd.hh", "hh\\:mm\\", "hh'unclosed", "hh\"unclosed",
            "ddddddddd", "hhh", "mmm", "sss", "ffffffff", "FFFFFFFF", "hh%%mm", "hh%",
        };
        var cbuf = new char[32];
        var bbuf = new byte[32];
        int caught = 0;
        for (int i = 0; i < bad.Length; ++i)
        {
            string f = bad[i];
            try { _ = ts.ToString(f, CultureInfo.InvariantCulture); return -(1 + i); }
            catch (FormatException e)
            {
                if (e.HResult != unchecked((int)0x80131537) || string.IsNullOrEmpty(e.Message))
                    return -(100 + i);
                caught = unchecked(caught * 31 ^ HashStr(e.Message));
            }
            try { _ = ts.TryFormat(cbuf, out _, f.AsSpan(), CultureInfo.InvariantCulture); return -(200 + i); }
            catch (FormatException e)
            {
                if (e.HResult != unchecked((int)0x80131537)) return -(300 + i);
                caught = unchecked(caught * 31 ^ HashStr(e.Message));
            }
            try { _ = ts.TryFormat(bbuf, out _, f.AsSpan(), CultureInfo.InvariantCulture); return -(400 + i); }
            catch (FormatException e)
            {
                if (e.HResult != unchecked((int)0x80131537)) return -(500 + i);
                caught = unchecked(caught * 31 ^ HashStr(e.Message));
            }
        }
        return unchecked(caught * 37 ^ HashStr(ts.ToString("c")) ^ x);
    }

    public static int ParseAndTryParseStandard(int x)
    {
        var ts = Pick(x);
        string sc = ts.ToString("c");
        string sg = ts.ToString("g", CultureInfo.InvariantCulture);
        string sG = ts.ToString("G", CultureInfo.InvariantCulture);

        if (TimeSpan.Parse(sc) != ts) return -1;
        if (TimeSpan.Parse(sc, CultureInfo.InvariantCulture) != ts) return -2;
        if (TimeSpan.Parse(sc.AsSpan(), CultureInfo.InvariantCulture) != ts) return -3;
        if (TimeSpan.Parse(sg, CultureInfo.InvariantCulture) != ts) return -4;
        if (TimeSpan.Parse(sG, CultureInfo.InvariantCulture) != ts) return -5;
        if (TimeSpan.Parse("  \t" + sc + "  ") != ts) return -6;

        if (!TimeSpan.TryParse(sc, out TimeSpan t1) || t1 != ts) return -7;
        if (!TimeSpan.TryParse(sc, CultureInfo.InvariantCulture, out TimeSpan t2) || t2 != ts) return -8;
        if (!TimeSpan.TryParse(sc.AsSpan(), out TimeSpan t3) || t3 != ts) return -9;
        if (!TimeSpan.TryParse(sG.AsSpan(), CultureInfo.InvariantCulture, out TimeSpan t4) || t4 != ts) return -10;

        // Specific grammar forms: days-only, h:m, h:m:s, d.h:m, d:h:m:s.fffffff
        if (TimeSpan.Parse("12") != TimeSpan.FromDays(12)) return -11;
        if (TimeSpan.Parse("-10675199") != TimeSpan.FromDays(-10675199)) return -12;
        if (TimeSpan.Parse("6:12") != new TimeSpan(6, 12, 0)) return -13;
        if (TimeSpan.Parse("-6:12:14.45") != new TimeSpan(0, -6, -12, -14, -450)) return -14;
        if (TimeSpan.Parse("1.02:03") != new TimeSpan(1, 2, 3, 0)) return -15;
        if (TimeSpan.Parse("10675199.02:48:05.4775807") != TimeSpan.MaxValue) return -16;
        if (TimeSpan.Parse("-10675199.02:48:05.4775808") != TimeSpan.MinValue) return -17;

        // TryParse failure must return false and set result to TimeSpan.Zero
        TimeSpan bad = TimeSpan.FromSeconds(9);
        if (TimeSpan.TryParse((string)null, out bad) || bad != TimeSpan.Zero) return -18;
        bad = TimeSpan.FromSeconds(9);
        if (TimeSpan.TryParse("", out bad) || bad != TimeSpan.Zero) return -19;
        bad = TimeSpan.FromSeconds(9);
        if (TimeSpan.TryParse("not-a-timespan".AsSpan(), out bad) || bad != TimeSpan.Zero) return -20;
        bad = TimeSpan.FromSeconds(9);
        if (TimeSpan.TryParse("10675200", CultureInfo.InvariantCulture, out bad) || bad != TimeSpan.Zero) return -21;
        bad = TimeSpan.FromSeconds(9);
        if (TimeSpan.TryParse("00:00:00.12345678".AsSpan(), CultureInfo.InvariantCulture, out bad) || bad != TimeSpan.Zero) return -22;

        return unchecked(HashTicks(t1.Ticks) ^ HashTicks(t4.Ticks) ^ x);
    }

    public static int ParseExactSingleAndSpan(int x)
    {
        var ts = Pick(x);
        string sc = ts.ToString("c");
        string sg = ts.ToString("g", CultureInfo.InvariantCulture);
        string sG = ts.ToString("G", CultureInfo.InvariantCulture);

        if (TimeSpan.ParseExact(sc, "c", CultureInfo.InvariantCulture) != ts) return -1;
        if (TimeSpan.ParseExact(sg, "g", CultureInfo.InvariantCulture) != ts) return -2;
        if (TimeSpan.ParseExact(sG, "G", CultureInfo.InvariantCulture) != ts) return -3;
        if (TimeSpan.ParseExact(sc.AsSpan(), "c".AsSpan(), CultureInfo.InvariantCulture, TimeSpanStyles.None) != ts) return -4;

        // Custom exact + AssumeNegative
        var pos = new TimeSpan(2, 5, 6, 7, 123);
        string custom = "2 days 05:06:07.123";
        string cfmt = "d' days 'hh\\:mm\\:ss\\.fff";
        if (TimeSpan.ParseExact(custom, cfmt, CultureInfo.InvariantCulture) != pos) return -5;
        if (TimeSpan.ParseExact(custom, cfmt, CultureInfo.InvariantCulture, TimeSpanStyles.AssumeNegative) != -pos) return -6;
        if (TimeSpan.ParseExact(custom.AsSpan(), cfmt.AsSpan(), CultureInfo.InvariantCulture, TimeSpanStyles.AssumeNegative) != -pos) return -7;

        if (!TimeSpan.TryParseExact(sc, "c", CultureInfo.InvariantCulture, out TimeSpan r1) || r1 != ts) return -8;
        if (!TimeSpan.TryParseExact(custom, cfmt, CultureInfo.InvariantCulture, TimeSpanStyles.AssumeNegative, out TimeSpan r2) || r2 != -pos) return -9;
        if (!TimeSpan.TryParseExact(custom.AsSpan(), cfmt.AsSpan(), CultureInfo.InvariantCulture, out TimeSpan r3) || r3 != pos) return -10;
        if (!TimeSpan.TryParseExact(custom.AsSpan(), cfmt.AsSpan(), CultureInfo.InvariantCulture, TimeSpanStyles.AssumeNegative, out TimeSpan r4) || r4 != -pos) return -11;

        // Negative failures
        if (TimeSpan.TryParseExact("01:02:03", "G", CultureInfo.InvariantCulture, out TimeSpan fail1) || fail1 != TimeSpan.Zero) return -12;
        if (TimeSpan.TryParseExact("01:02:03".AsSpan(), "G".AsSpan(), CultureInfo.InvariantCulture, TimeSpanStyles.None, out TimeSpan fail2) || fail2 != TimeSpan.Zero) return -13;
        if (TimeSpan.TryParseExact((string)null, "c", null, out _)) return -14;
        if (TimeSpan.TryParseExact("01:02:03", (string)null, null, out _)) return -15;

        return unchecked(HashTicks(r1.Ticks) ^ HashTicks(r2.Ticks) ^ HashTicks(r4.Ticks) ^ x);
    }

    public static int ParseExactMultiple(int x)
    {
        var ts = Pick(x);
        string[] fmts = { "d' days 'hh\\:mm\\:ss\\.fff", "G", "g", "c" };
        string sc = ts.ToString("c");
        string sG = ts.ToString("G", CultureInfo.InvariantCulture);

        if (TimeSpan.ParseExact(sc, fmts, CultureInfo.InvariantCulture) != ts) return -1;
        if (TimeSpan.ParseExact(sG, fmts, CultureInfo.InvariantCulture, TimeSpanStyles.None) != ts) return -2;
        if (TimeSpan.ParseExact(sc.AsSpan(), fmts, CultureInfo.InvariantCulture, TimeSpanStyles.None) != ts) return -3;
        if (TimeSpan.ParseExact("3 days 04:05:06.789", fmts, CultureInfo.InvariantCulture, TimeSpanStyles.AssumeNegative) != -new TimeSpan(3, 4, 5, 6, 789)) return -4;

        if (!TimeSpan.TryParseExact(sc, fmts, CultureInfo.InvariantCulture, out TimeSpan m1) || m1 != ts) return -5;
        if (!TimeSpan.TryParseExact(sG, fmts, CultureInfo.InvariantCulture, TimeSpanStyles.None, out TimeSpan m2) || m2 != ts) return -6;
        if (!TimeSpan.TryParseExact(sc.AsSpan(), fmts, CultureInfo.InvariantCulture, out TimeSpan m3) || m3 != ts) return -7;
        if (!TimeSpan.TryParseExact("3 days 04:05:06.789".AsSpan(), fmts, CultureInfo.InvariantCulture, TimeSpanStyles.AssumeNegative, out TimeSpan m4) || m4 != -new TimeSpan(3, 4, 5, 6, 789)) return -8;

        // Failure cases
        if (TimeSpan.TryParseExact("not-valid", fmts, CultureInfo.InvariantCulture, out TimeSpan f1) || f1 != TimeSpan.Zero) return -9;
        if (TimeSpan.TryParseExact("01:02:03", new string[0], CultureInfo.InvariantCulture, out TimeSpan f2) || f2 != TimeSpan.Zero) return -10;
        if (TimeSpan.TryParseExact("01:02:03", (string[])null, CultureInfo.InvariantCulture, out _)) return -11;

        return unchecked(HashTicks(m1.Ticks) ^ HashTicks(m2.Ticks) ^ HashTicks(m4.Ticks) ^ x);
    }

    public static int ParseErrorsAndOverflow(int x)
    {
        int caught = 0;

        // 1. ArgumentNullException
        try { _ = TimeSpan.Parse((string)null); return -1; }
        catch (ArgumentNullException e) { if (e.HResult != unchecked((int)0x80004003) || string.IsNullOrEmpty(e.Message)) return -2; ++caught; }

        try { _ = TimeSpan.ParseExact((string)null, "c", null); return -3; }
        catch (ArgumentNullException e) { if (e.HResult != unchecked((int)0x80004003)) return -4; ++caught; }

        try { _ = TimeSpan.ParseExact("00:00:00", (string)null, null); return -5; }
        catch (ArgumentNullException e) { if (e.HResult != unchecked((int)0x80004003)) return -6; ++caught; }

        try { _ = TimeSpan.ParseExact("00:00:00", (string[])null, null); return -7; }
        catch (ArgumentNullException e) { if (e.HResult != unchecked((int)0x80004003)) return -8; ++caught; }

        // 2. ArgumentException on invalid TimeSpanStyles
        try { _ = TimeSpan.ParseExact("00:00:00", "c", null, (TimeSpanStyles)2); return -9; }
        catch (ArgumentException e) { if (e.HResult != unchecked((int)0x80070057) || string.IsNullOrEmpty(e.Message)) return -10; ++caught; }

        try { _ = TimeSpan.TryParseExact("00:00:00", "c", null, (TimeSpanStyles)(-1), out _); return -11; }
        catch (ArgumentException e) { if (e.HResult != unchecked((int)0x80070057)) return -12; ++caught; }

        // 3. FormatException with real CoreLib SR message
        string[] badFormat = { "", "   ", "abc", "1:2:3:4:5", "01:02:03.abc" };
        for (int i = 0; i < badFormat.Length; ++i)
        {
            try { _ = TimeSpan.Parse(badFormat[i], CultureInfo.InvariantCulture); return -(20 + i); }
            catch (FormatException e)
            {
                if (e.HResult != unchecked((int)0x80131537) || string.IsNullOrEmpty(e.Message))
                    return -(30 + i);
                caught = unchecked(caught * 31 ^ HashStr(e.Message));
            }
        }
        try { _ = TimeSpan.ParseExact("00:00:00", "x", CultureInfo.InvariantCulture); return -40; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -41; caught = unchecked(caught * 31 ^ HashStr(e.Message)); }

        try { _ = TimeSpan.ParseExact("00:00:00", new string[0], CultureInfo.InvariantCulture); return -42; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -43; caught = unchecked(caught * 31 ^ HashStr(e.Message)); }

        // 4. OverflowException with real CoreLib SR message
        string[] overflowInputs =
        {
            "10675200",
            "-10675200",
            "10675199.02:48:05.4775808",
            "-10675199.02:48:05.4775809",
            "1.25:00:00",
            "00:60:00",
            "00:00:60",
            "00:00:00.12345678",
        };
        for (int i = 0; i < overflowInputs.Length; ++i)
        {
            try { _ = TimeSpan.Parse(overflowInputs[i], CultureInfo.InvariantCulture); return -(60 + i); }
            catch (OverflowException e)
            {
                if (e.HResult != unchecked((int)0x80131516) || string.IsNullOrEmpty(e.Message))
                    return -(80 + i);
                caught = unchecked(caught * 31 ^ HashStr(e.Message));
            }
        }

        // Recovery after all exception kinds
        var ok = TimeSpan.Parse(Pick(x).ToString("c"));
        return unchecked(caught * 41 ^ HashTicks(ok.Ticks) ^ x);
    }

    public static int ConstrainedAndBoxedInterfaces(int x)
    {
        var ts = Pick(x);
        // 1. Constrained Object.ToString() on TimeSpan
        string sCon = ts.ToString();

        // 2. Boxed Object.ToString()
        object obj = ts;
        string sObj = obj.ToString();
        if (sObj != sCon) return -1;

        // 3. Boxed IFormattable.ToString(string, IFormatProvider)
        string sC = ((IFormattable)ts).ToString("c", null);
        string sG = ((IFormattable)ts).ToString("G", CultureInfo.InvariantCulture);
        string sDtfi = ((IFormattable)ts).ToString("g", DateTimeFormatInfo.InvariantInfo);
        if (sC != sCon || sG != ts.ToString("G", CultureInfo.InvariantCulture) || sDtfi != ts.ToString("g", DateTimeFormatInfo.InvariantInfo)) return -2;

        // 4. Boxed ISpanFormattable.TryFormat
        ISpanFormattable sf = ts;
        var cbuf = new char[40];
        var bbuf = new byte[40];
        if (!sf.TryFormat(cbuf, out int cn, "G".AsSpan(), CultureInfo.InvariantCulture) || HashChars(cbuf.AsSpan(0, cn)) != HashStr(sG)) return -3;
        if (!sf.TryFormat(cbuf, out int cn2, "g".AsSpan(), DateTimeFormatInfo.InvariantInfo) || HashChars(cbuf.AsSpan(0, cn2)) != HashStr(sDtfi)) return -4;
        if (sf.TryFormat(cbuf.AsSpan(0, 4), out int sn, "G".AsSpan(), null) || sn != 0) return -5;

        // 5. Boxed IUtf8SpanFormattable.TryFormat
        IUtf8SpanFormattable uf = ts;
        if (!uf.TryFormat(bbuf, out int bn, "c".AsSpan(), null) || !EqualsUtf8(sC, bbuf.AsSpan(0, bn))) return -6;
        if (!uf.TryFormat(bbuf, out int bn2, "G".AsSpan(), DateTimeFormatInfo.InvariantInfo) || !EqualsUtf8(sG, bbuf.AsSpan(0, bn2))) return -7;
        if (uf.TryFormat(bbuf.AsSpan(0, 4), out int sb, "G".AsSpan(), null) || sb != 0) return -8;

        // 6. FormatException via boxed interface dispatch
        int caught = 0;
        try { _ = ((IFormattable)ts).ToString("x", null); return -9; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -10; ++caught; }
        try { _ = sf.TryFormat(cbuf, out _, "x".AsSpan(), null); return -11; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -12; ++caught; }
        try { _ = uf.TryFormat(bbuf, out _, "x".AsSpan(), null); return -13; }
        catch (FormatException e) { if (e.HResult != unchecked((int)0x80131537)) return -14; ++caught; }
        if (caught != 3) return -15;

        return unchecked(HashStr(sObj) ^ HashStr(sG) ^ HashStr(sDtfi) ^ cn ^ bn ^ x);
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
    private static WeakReference FormatParseAndDrop(TimeSpan ts, out int hash)
    {
        var cbuf = new char[40];
        var bbuf = new byte[40];
        object boxed = ts;
        var h = new Holder
        {
            Text = ts.ToString("c"),
            Boxed = boxed,
            Tag = 77,
        };
        string keepG = ts.ToString("G", CultureInfo.InvariantCulture);
        bool okC = ts.TryFormat(cbuf, out int cn, "c".AsSpan(), null);
        bool okB = ts.TryFormat(bbuf, out int bn, "G".AsSpan(), CultureInfo.InvariantCulture);
        string boxedS = boxed.ToString();
        TimeSpan parsed = TimeSpan.Parse(h.Text, CultureInfo.InvariantCulture);
        int bad = 0;
        try { _ = TimeSpan.Parse("10675200", CultureInfo.InvariantCulture); } catch (OverflowException) { bad += 1; }
        try { _ = ts.ToString("x", CultureInfo.InvariantCulture); } catch (FormatException) { bad += 2; }
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (!okC || !okB || bad != 3 || h.Tag != 77 || parsed != ts || boxedS != boxed.ToString() ||
            (TimeSpan)h.Boxed != ts || TimeSpan.Parse(keepG, CultureInfo.InvariantCulture) != ts)
        {
            hash = -1;
            return null;
        }
        hash = unchecked(HashStr(h.Text) ^ HashStr(keepG) ^ HashStr(boxedS) ^ HashChars(cbuf.AsSpan(0, cn)) ^ HashBytes(bbuf.AsSpan(0, bn)));
        return new WeakReference(h);
    }

    public static int GcRootsAndUnwind(int x)
    {
        var ts = Pick(x);
        var weak = FormatParseAndDrop(ts, out int h1);
        if (weak == null || h1 == -1) return -1;
        if (!Released(weak)) return -2;
        string after = ts.ToString("c");
        return unchecked(h1 ^ HashStr(after) ^ x);
    }

    public static int Control(int x) => unchecked(x * 5 + 11);
}
