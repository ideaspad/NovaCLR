using System;
using System.Globalization;

public static class Time31Cases
{
    public static int RequireSeconds(int x)
    {
        string text = (x & 1) == 0 ? "1:2:3:.1" : "-1:2:3:.45";
        var value = TimeSpan.FromDays(5);
        int result = TimeSpan.TryParseExact(text, "G", CultureInfo.InvariantCulture, out value) ? 1 : 0;
        result += value.Ticks == 0 ? 2 : 0;
        try
        {
            result += TimeSpan.ParseExact(text, "G", null).Hours;
        }
        catch (FormatException)
        {
            result += 4;
        }
        return result;
    }

    public static int ShortAndFull(int x)
    {
        string text = (x & 1) == 0 ? "1:2:3:.1" : "-1:2:3:.45";
        string complete = (x & 1) == 0 ? "1:2:3:0.1" : "-1:2:3:0.45";
        TimeSpan a = TimeSpan.ParseExact(text, "g", null);
        TimeSpan b = TimeSpan.ParseExact(complete, "G", null);
        bool ok = TimeSpan.TryParseExact(text.AsSpan(), "G".AsSpan(), null, out TimeSpan c);
        return (int)a.Ticks ^ (int)(b.Ticks >> 32) ^ (int)c.Ticks ^ (ok ? 1 : 0);
    }
}
