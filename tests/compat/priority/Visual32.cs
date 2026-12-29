#nullable disable
using System;
using DateType = Microsoft.VisualBasic.CompilerServices.DateType;
using Conversions = Microsoft.VisualBasic.CompilerServices.Conversions;
using ObjectType = Microsoft.VisualBasic.CompilerServices.ObjectType;
using DateFormat = Microsoft.VisualBasic.DateFormat;
using ST = Microsoft.VisualBasic.CompilerServices.StringType;
using Like = Microsoft.VisualBasic.CompilerServices.LikeOperator;
using Compare = Microsoft.VisualBasic.CompareMethod;
using F = Microsoft.VisualBasic.Financial;
using D = Microsoft.VisualBasic.DueDate;
using T = Microsoft.VisualBasic.TriState;
using V = Microsoft.VisualBasic.Conversion;
using S = Microsoft.VisualBasic.Strings;
using I = Microsoft.VisualBasic.Information;

public static class Visual32Cases
{
    private static int Q(double v) => (int)(v * 1000);
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int result = 17;
        for (int i = 0; i < value.Length; ++i) result = unchecked(result * 31 + value[i]);
        return result;
    }

    public static int Depreciation(int x)
    {
        double cost = 1000 + (x & 255);
        double period = 1 + (x & 3);
        return Q(F.DDB(cost, 56, 5, period)) + 3 * Q(F.SLN(cost, 56, 5))
            + 7 * Q(F.SYD(cost, 56, 5, period)) + Q(F.DDB(cost, 56, 5, 5, 2.5));
    }

    public static int DepreciationBounds(int x)
    {
        try { return Q(F.SLN(100, 5, 0)); }
        catch (ArgumentException) { x += 19; }
        try { return Q(F.SYD(100, 5, 10, 11)); }
        catch (ArgumentException) { x += 7; }
        try { return Q(F.DDB(100, 5, 5, 1, 0)); }
        catch (ArgumentException) { return x + 17; }
    }

    public static int DepreciationFraction(int x)
    {
        return Q(F.DDB(200, 50, 10, 1.5, 2)) + Q(F.DDB(20, 25, 2, 1))
            + Q(F.DDB(100, 10, 5, 3, 8)) + Q(F.SLN(100, 7, -5)) + Q(F.SYD(-23, 3, 4.5, 1.25)) + x;
    }

    public static int Annuity(int x)
    {
        double rate = x < 0 ? -0.025 : x == 0 ? 0 : 0.013;
        return Q(F.PV(rate, 12, 20, 100)) + 3 * Q(F.PV(rate, 12, 20, 100, D.BegOfPeriod))
            + 5 * Q(F.FV(rate, 12, 7, 101)) + 7 * Q(F.FV(rate, 12, 7, 101, D.BegOfPeriod));
    }

    public static int Payments(int x)
    {
        double rate = x == 0 ? 0 : 0.0075;
        double per = 1 + (x & 3);
        return Q(F.Pmt(rate, 12, 1000, 33)) + 3 * Q(F.Pmt(rate, 12, 1000, 33, D.BegOfPeriod))
            + 5 * Q(F.IPmt(rate, per, 12, 1000, 33)) + 7 * Q(F.PPmt(rate, per, 12, 1000, 33))
            + 11 * Q(F.IPmt(rate, per, 12, 1000, 33, D.BegOfPeriod))
            + 13 * Q(F.PPmt(rate, per, 12, 1000, 33, D.BegOfPeriod));
    }

    public static int PaymentErrors(int x)
    {
        try { return Q(F.Pmt(0.01, 0, 1000, 0)); }
        catch (ArgumentException) { x += 9; }
        try { return Q(F.IPmt(0.01, 25, 24, 1000, 0)); }
        catch (ArgumentException) { x += 13; }
        try { return Q(F.PPmt(0.01, 0, 24, 1000, 0)); }
        catch (ArgumentException) { return x + 21; }
    }

    public static int Periods(int x)
    {
        double rate = x < 0 ? -0.01 : x == 0 ? 0 : 0.03;
        return Q(F.NPer(rate, -40, 500, 0)) + 11 * Q(F.NPer(rate, -40, 500, 60, D.BegOfPeriod));
    }

    public static int Rates(int x)
    {
        double n = (x & 7) + 10;
        return Q(F.Rate(n, -120, 900, 0, D.EndOfPeriod, 0.05) * 100)
            + Q(F.Rate(n, -50, 700, 0, D.BegOfPeriod, 0.01) * 100);
    }

    public static int RateErrors(int x)
    {
        try { return Q(F.Rate(0, -1, 2, 0)); }
        catch (ArgumentException) { x += 7; }
        try { return Q(F.NPer(0, 0, 10, 123)); }
        catch (ArgumentException) { x += 3; }
        try { return Q(F.NPer(0.1, -10, 100, -100)); }
        catch (ArgumentException) { x += 19; }
        try { return Q(F.NPer(0.1, 0, 0, -100)); }
        catch (ArgumentException) { x += 23; }
        try { return Q(F.NPer(0.1, 0, 100, 0)); }
        catch (ArgumentException) { x += 29; }
        try { return Q(F.NPer(-1, 10, 1, 0)); }
        catch (ArgumentException) { return x + 11; }
    }

    public static int Bounds(int x)
    {
        var a = new int[x & 3];
        var b = new string[x & 7];
        var c = new char[x & 15];
        return I.LBound(a) + I.UBound(a) + 3 * I.UBound(b, 1) + 7 * I.UBound(c, 1);
    }

    public static int BoundErrors(int x)
    {
        var a = new int[3];
        try { return I.LBound(null, 1); }
        catch (ArgumentNullException) { x += 7; }
        try { return I.UBound(a, 2); }
        catch (RankException) { x += 17; }
        try { return I.LBound(a, 0); }
        catch (RankException) { return x + 9; }
    }

    public static int ValText(int x)
    {
        var input = x == 0 ? "1 2\t3.4D-1hello" : x > 0 ? "-.5e2kg" : "1,200";
        return Q(V.Val(input)) + Q(V.Val("1.25.5")) + Q(V.Val("0.25!")) + Q(V.Val((string)null));
    }

    public static int ValRadix(int x)
    {
        return Q(V.Val("&Hffff")) + 7 * Q(V.Val("&HFFFF&")) + 3 * Q(V.Val("&O177777"))
            + Q(V.Val("&H FF x")) + Q(V.Val("&H8000")) + x;
    }

    public static int ValObject(int x)
    {
        object flag = x < 0;
        object value = x & 15;
        object text = "-13.5kg";
        return Q(V.Val(flag)) + Q(V.Val(value)) + Q(V.Val(text))
            + Q(V.Val((object)null)) + Q(V.Val((object)'8'));
    }

    public static int ValErrors(int x)
    {
        try { return Q(V.Val("3.0%")); }
        catch (InvalidCastException) { x += 13; }
        try { return Q(V.Val("999999%")); }
        catch (OverflowException) { x += 11; }
        try { return Q(V.Val("1e999")); }
        catch (OverflowException) { x += 3; }
        try { return Q(V.Val(DBNull.Value)); }
        catch (ArgumentException) { return x + 5; }
    }

    public static int DateFormats(int x)
    {
        DateTime date = new DateTime(2020, 4, 5 + (x & 3), 13, 44, 23);
        return Hash(S.FormatDateTime(date)) + 3 * Hash(S.FormatDateTime(date, DateFormat.LongDate))
            + 7 * Hash(S.FormatDateTime(date, DateFormat.ShortDate))
            + 11 * Hash(S.FormatDateTime(date, DateFormat.LongTime))
            + 13 * Hash(S.FormatDateTime(date, DateFormat.ShortTime));
    }

    public static int GeneralDates(int x)
    {
        DateTime date = new DateTime(2004, 2, 1 + (x & 3));
        DateTime time = new DateTime(1, 1, 1, 5, 4, 3);
        int result = Hash(S.FormatDateTime(date)) + Hash(S.FormatDateTime(time))
            + Hash(S.FormatDateTime(DateTime.MinValue));
        try { return Hash(S.FormatDateTime(date, (Microsoft.VisualBasic.DateFormat)5)); }
        catch (ArgumentException) { return result; }
    }

    public static int NumberFormats(int x)
    {
        object value = x == 0 ? 0 : x < 0 ? -.125 : 12345.625;
        return Hash(S.FormatNumber(value)) + 3 * Hash(S.FormatCurrency(value))
            + 5 * Hash(S.FormatPercent(value)) + 7 * Hash(S.FormatNumber(value, 2, T.False, T.True, T.False))
            + 11 * Hash(S.FormatCurrency(value, 2, T.False, T.True, T.True))
            + 13 * Hash(S.FormatPercent(value, 2, T.False, T.True, T.True));
    }

    public static int NamedFormats(int x)
    {
        object value = x == 0 ? 0 : x < 0 ? -.125 : 12345.625;
        return Hash(S.Format(value, "Fixed")) + 3 * Hash(S.Format(value, "Standard"))
            + 5 * Hash(S.Format(value, "Currency")) + 7 * Hash(S.Format(value, "Percent"))
            + 11 * Hash(S.Format(value, "Scientific")) + 13 * Hash(S.Format(value, "Yes/No"))
            + 17 * Hash(S.Format(value, "On/Off")) + 19 * Hash(S.Format(value, "True/False"));
    }

    public static int CellFormats(int x)
    {
        object value = x == 0 ? 0 : x < 0 ? -.125 : 12345.625;
        return Hash(S.Format(value, "0.00")) + 3 * Hash(S.Format(value, "0.##"))
            + 5 * Hash(S.Format(value, "N3")) + 7 * Hash(S.Format(value, "F3"))
            + 11 * Hash(S.Format(value, "0.00%")) + 13 * Hash(S.Format(value, "#,###.0"))
            + 17 * Hash(S.Format(value)) + 19 * Hash(S.Format(value, "General Number"));
    }

    public static int TextFormats(int x)
    {
        object value = x == 0 ? "0" : x < 0 ? "-0.25" : "123.45";
        return Hash(S.FormatNumber(value)) + 3 * Hash(S.FormatPercent(value))
            + 5 * Hash(S.FormatCurrency(value)) + 7 * Hash(S.Format(value, "Fixed"))
            + 11 * Hash(S.Format(value, "On/Off")) + 13 * Hash(S.Format(null))
            + 17 * Hash(S.Format("abc", "Percent"));
    }

    public static int FormatErrors(int x)
    {
        try { return Hash(S.FormatNumber(x, -2)); }
        catch (ArgumentException) { x += 19; }
        try { return Hash(S.FormatCurrency(x, -2)); }
        catch (ArgumentOutOfRangeException) { x += 11; }
        try { return Hash(S.FormatPercent(x, 2, (T)1)); }
        catch (ArgumentException) { x += 7; }
        try { return Hash(S.FormatPercent(true)); }
        catch (InvalidCastException) { x += 3; }
        try { return Hash(S.FormatNumber("not a number")); }
        catch (InvalidCastException) { return x + 5; }
    }

    public static int DateConversions(int x)
    {
        string date = x == 0 ? "2024-02-29" : x < 0 ? "03:04 PM" : "04/05/2020 13:45:03";
        object data = date;
        var a = Conversions.ToDate(date);
        var b = Conversions.ToDate(data);
        var c = DateType.FromObject(data);
        var d = DateType.FromString(date);
        var e = DateType.FromString(date, System.Globalization.CultureInfo.InvariantCulture);
        return a.Year + 3 * b.Month + 7 * c.Day + 11 * d.Hour + 13 * e.Minute
            + (I.IsDate(data) ? 19 : 0) + (I.IsDate(x) ? 23 : 0);
    }

    public static int BoxedDates(int x)
    {
        DateTime date = new DateTime(2020, 4, (x & 3) + 1, 13, 23, 47);
        object data = date;
        var a = Conversions.ToDate(data);
        var b = DateType.FromObject(data);
        return (I.IsDate(data) ? 1 : 0) + 3 * a.Day + 7 * b.Hour + 11 * (int)I.VarType(data)
            + Hash(Conversions.ToString(data)) + Hash(I.TypeName(data));
    }

    public static int DateText(int x)
    {
        var a = new DateTime(2020, 4, (x & 3) + 1);
        var b = new DateTime(1899, 12, 30, 05, 23, 47);
        var c = new DateTime(2024, 2, 29, 12, 34, 56);
        return Hash(Conversions.ToString(a))
            + Hash(ST.FromDate(b))
            + Hash(Conversions.ToString(c));
    }

    public static int InvalidDates(int x)
    {
        object empty = null;
        var a = Conversions.ToDate(empty);
        int hash = x + a.Year + (I.IsDate(empty) ? 31 : 0) + (I.IsDate("2021-02-29") ? 71 : 0);
        try { return Conversions.ToDate((string)null).Day; }
        catch (InvalidCastException) { hash += 13; }
        try { return DateType.FromString("not a date", null).Day; }
        catch (InvalidCastException) { hash += 23; }
        try { return DateType.FromObject(x).Day; }
        catch (InvalidCastException) { return hash + 43; }
    }

    public static int Wildcards(int x)
    {
        var name = x == 0 ? "run-A1.txt" : x < 0 ? "Run-b2.TXT" : "run-A.txt";
        return (Like.LikeString(name, "run-?#.txt", Compare.Binary) ? 1 : 0)
            + (Like.LikeString(name, "*-[a-z]#.txt", Compare.Text) ? 2 : 0)
            + (ST.StrLike(name, "*.[tT][xX][tT]", Compare.Binary) ? 4 : 0)
            + (ST.StrLikeBinary(name, "run-*.txt") ? 8 : 0)
            + (ST.StrLikeText(name, "run-*.txt") ? 16 : 0);
    }

    public static int PatternClasses(int x)
    {
        var input = x < 0 ? "X" : x == 0 ? "7" : "m";
        return (Like.LikeString(input, "[!a-z]", Compare.Binary) ? 1 : 0)
            + (Like.LikeString(input, "[a-z0-9]", Compare.Text) ? 2 : 0)
            + (Like.LikeString(input, "[-a-z]", Compare.Binary) ? 4 : 0)
            + (Like.LikeString("[]", "[[]]", Compare.Binary) ? 8 : 0)
            + (Like.LikeString("?", "[?]", Compare.Binary) ? 16 : 0)
            + (Like.LikeString("!", "[!]", Compare.Binary) ? 32 : 0)
            + (Like.LikeString("a*", "a[][*]", Compare.Binary) ? 64 : 0)
            + (Like.LikeString("\u0663", "#", Compare.Binary) ? 128 : 0);
    }

    public static int ObjectPatterns(int x)
    {
        object data = x & 255;
        object pattern = x == 0 ? "#" : "##*";
        object result = Like.LikeObject(data, pattern, Compare.Binary);
        try
        {
            return (Conversions.ToBoolean(result) ? 1 : 0)
                + (ObjectType.LikeObj(data, pattern, Compare.Binary) ? 2 : 0)
                + (Like.LikeString(null, "*", Compare.Text) ? 4 : 0)
                + (Like.LikeString(null, null, Compare.Binary) ? 8 : 0)
                + (ST.StrLikeBinary("", "[]") ? 16 : 0);
        }
        catch (ArgumentOutOfRangeException) { return x + 131; }
    }

    public static int InvalidPatterns(int x)
    {
        try { return Like.LikeString("abc", "[z-a]", Compare.Binary) ? 1 : 2; }
        catch (ArgumentException) { x += 9; }
        try { return ST.StrLikeText("abc", "[") ? 3 : 4; }
        catch (ArgumentException) { x += 17; }
        try { return ST.StrLikeBinary(null, "*") ? 5 : 6; }
        catch (NullReferenceException) { return x + 31; }
    }
}
