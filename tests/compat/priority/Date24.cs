using System;
using Microsoft.VisualBasic;

public static class Date24Cases
{
    public static int Clocks(int x)
    {
        var utc = DateTime.UtcNow;
        var now = DateTime.Now;
        var today = DateTime.Today;
        if (utc.Kind != DateTimeKind.Utc || now.Kind != DateTimeKind.Local) return -1;
        if (today.Kind != DateTimeKind.Local || today.TimeOfDay != TimeSpan.Zero) return -2;
        if (utc <= DateTime.UnixEpoch || (now - utc.ToLocalTime()).Duration().TotalSeconds > 60) return -3;
        if ((today - now.Date).Duration().TotalDays > 1) return -4;
        return x ^ (int)now.Kind;
    }

    public static int FileLocal(int x)
    {
        long file = new DateTime(2024, x < 0 ? 1 : 7, 22, 12, 1, 2, DateTimeKind.Utc).ToFileTimeUtc() + x;
        var actual = DateTime.FromFileTime(file);
        var utc = DateTime.FromFileTimeUtc(file);
        if (actual.Kind != DateTimeKind.Local || utc.ToLocalTime() != actual) return -1;
        if (actual.Ticks % TimeSpan.TicksPerMinute != utc.Ticks % TimeSpan.TicksPerMinute) return -2;
        return (int)(actual.Ticks % TimeSpan.TicksPerMinute) ^ (int)actual.Kind;
    }

    public static int RejectFile(int x)
    {
        try { return DateTime.FromFileTime(x < 0 ? (long)x : long.MaxValue - x).Year; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "fileTime" ? 12 : -1; }
    }

    public static int BasicClocks(int x)
    {
        var now = DateAndTime.Now;
        var today = DateAndTime.Today;
        var time = DateAndTime.TimeOfDay;
        if ((today - now.Date).Duration().TotalDays > 1 || today.TimeOfDay != TimeSpan.Zero) return -1;
        if (time.Date != DateTime.MinValue || time.Ticks % TimeSpan.TicksPerSecond != 0) return -2;
        var dateText = DateAndTime.DateString;
        var timeText = DateAndTime.TimeString;
        double seconds = DateAndTime.Timer;
        if (seconds < 0 || seconds >= 86400) return -3;
        return (int)now.Kind * 100 + (int)today.Kind * 10 + (int)time.Kind +
            dateText.Length * 1000 + timeText.Length * 10000 + dateText[4] + timeText[2];
    }

    public static int Compact(int x)
    {
        var date = new DateTime(x < 0 ? 5 : 2024, 12, 3, 22, 4, 52, DateTimeKind.Utc);
        var text = date.ToString("yyy-M-d h:m:s t %y %M %d %H %s");
        var expected = x < 0 ? "005-12-3 10:4:52 P 5 12 3 22 52" : "2024-12-3 10:4:52 P 24 12 3 22 52";
        return text == expected ? text.Length : -1;
    }

    public static int Fraction(int x)
    {
        var date = new DateTime(2000, 2, 29, 0, 4, 3, DateTimeKind.Utc).AddTicks(x < 0 ? 1234000 : x == 0 ? 0 : 1);
        var text = date.ToString("HH:mm:ss.FFFFFFFK");
        var time = TimeOnly.FromDateTime(date).ToString("H:m:s.FFF");
        if (x < 0) return text == "00:04:03.1234Z" && time == "0:4:3.123" ? 1 : -1;
        if (time != "0:4:3") return -2;
        return text == (x == 0 ? "00:04:03Z" : "00:04:03.0000001Z") ? 2 : -3;
    }

    public static int BadFormats(int x)
    {
        try
        {
            var date = new DateTime(2024, 6, 1);
            if (x < 0) return date.ToString("ss.FFFFFFFF").Length;
            if (x == 0) return date.ToString("%%").Length;
            return date.ToString("yyyy%").Length;
        }
        catch (FormatException) { return 10; }
    }
}
