using System;
using System.Xml;

public static class Xml24Cases
{
    private static int Hash(string s)
    {
        int value = 17;
        for (int i = 0; i < s.Length; ++i) value = unchecked(value * 31 + s[i]);
        return value;
    }

    public static int DurationUnits(int x)
    {
        TimeSpan t = XmlConvert.ToTimeSpan(x < 0 ? "-P1Y14M1DT123H24M60S" : "\u00a0P1Y12M\t");
        return t.Days ^ Hash(XmlConvert.ToString(t));
    }

    public static int DurationFraction(int x)
    {
        TimeSpan t = XmlConvert.ToTimeSpan(x < 0 ? "-PT.50000012S" : x == 0 ? "PT.S" : "PT1.12345678999S");
        return unchecked((int)t.Ticks) ^ Hash(XmlConvert.ToString(t));
    }

    public static int DurationTicks(int x)
    {
        TimeSpan t = TimeSpan.FromTicks(x);
        string s = XmlConvert.ToString(t);
        return Hash(s) ^ unchecked((int)XmlConvert.ToTimeSpan(s).Ticks);
    }

    public static int DurationLimits(int x)
    {
        string s = XmlConvert.ToString(x < 0 ? TimeSpan.MinValue : TimeSpan.MaxValue);
        long ticks = XmlConvert.ToTimeSpan(s).Ticks;
        return Hash(s) ^ unchecked((int)(ticks >> 32)) ^ unchecked((int)ticks);
    }

    public static int DurationOverflow(int x)
    {
        string s = x < 0 ? "-P10675199DT2H48M5.4775809S" :
            x == 0 ? "P2147483647D" : "P10675199DT2H48M5.4775808S";
        try { return XmlConvert.ToTimeSpan(s).Days; }
        catch (OverflowException) { return x ^ 311; }
    }

    public static int DurationInvalid(int x)
    {
        string s = x == 0 ? "P1DT" : x == -1 ? "P2M1Y" :
            x == 1 ? "PT1M1M" : x < 0 ? "PT2147483648S" : "P1.5D";
        try { return XmlConvert.ToTimeSpan(s).Days; }
        catch (FormatException) { return x ^ 73; }
    }

    public static int DurationNull(int x)
    {
        try { return XmlConvert.ToTimeSpan(x == 0 ? null! : x < 0 ? "P" : "+PT1S").Days; }
        catch (FormatException) { return x ^ 61; }
    }
}
