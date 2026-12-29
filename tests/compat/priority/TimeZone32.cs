#pragma warning disable CS0618 // Exercise the legacy TimeZone API itself.
using System;
using System.Globalization;

public static class TimeZone32Cases
{
    public static int CalendarDateErrors(int x)
    {
        int result = x;
        Calendar c = new GregorianCalendar();
        try { c.ToDateTime(0, 1, 1, 0, 0, 0, 0); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == null ? 1 : 0; }
        c = new TaiwanCalendar();
        int month = (x & 1) == 0 ? 0 : 13;
        try { c.ToDateTime(112, month, 1, 0, 0, 0, 0); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == null ? 2 : 0; }
        try { c.GetDaysInMonth(112, month); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == "month" ? 4 : 0; }
        c = new JapaneseCalendar();
        try { c.ToDateTime(4, month, 1, 0, 0, 0, 0); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == null ? 8 : 0; }
        return result;
    }

    public static int WeeksAtMinimum(int x)
    {
        Calendar c = new GregorianCalendar();
        var rule = CalendarWeekRule.FirstFullWeek;
        var start = (x & 1) == 0 ? DayOfWeek.Saturday : DayOfWeek.Sunday;
        int result = c.GetWeekOfYear(c.MinSupportedDateTime, rule, start);
        long delta = (x & 127) + 1;
        try { c.GetWeekOfYear(c.MinSupportedDateTime.AddTicks(delta), rule, start); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == "value" ? 128 : 0; }
        c = new HijriCalendar { HijriAdjustment = 0 };
        result += 1000 * c.GetWeekOfYear(c.MinSupportedDateTime, rule, start);
        try { c.GetWeekOfYear(c.MinSupportedDateTime.AddTicks(delta), rule, start); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == "time" ? 256 : 0; }
        return result;
    }

    public static int CloneGregorian(int x)
    {
        var original = new GregorianCalendar(GregorianCalendarTypes.MiddleEastFrench);
        original.TwoDigitYearMax = 2029;
        Calendar frozen = Calendar.ReadOnly(original);
        var clone = (GregorianCalendar)frozen.Clone();
        int result = clone.TwoDigitYearMax * 11 + (int)clone.CalendarType * 3;
        clone.TwoDigitYearMax = 1999 + (x & 63);
        clone.CalendarType = GregorianCalendarTypes.Localized;
        return result + (clone.IsReadOnly ? 1 : 0) + (frozen.IsReadOnly ? 2 : 0)
            + frozen.TwoDigitYearMax + clone.TwoDigitYearMax * 31 + (int)original.CalendarType;
    }

    public static int CloneHijri(int x)
    {
        var source = new HijriCalendar { HijriAdjustment = (x & 3) - 1 };
        Calendar first = (Calendar)source.Clone();
        var second = (HijriCalendar)first.Clone();
        var d = new DateTime(2024, 5, 9);
        int result = second.HijriAdjustment * 31 + first.GetDayOfMonth(d);
        second.HijriAdjustment = 2;
        source.HijriAdjustment = -2;
        return result + second.GetDayOfMonth(d) * 71 + first.GetDayOfMonth(d) * 17 + source.GetDayOfMonth(d);
    }

    public static int CloneCasts(int x)
    {
        Calendar c = new ChineseLunisolarCalendar();
        var clone = (Calendar)c.Clone();
        int result = x;
        if (clone is EastAsianLunisolarCalendar lunar)
            result += lunar.GetSexagenaryYear(new DateTime(2024, 4, 2));
        if (clone is JapaneseCalendar) result += 10000;
        try { return ((JapaneseCalendar)clone).TwoDigitYearMax; }
        catch (InvalidCastException) { result += 64; }
        return result;
    }

    public static int CloneJapanese(int x)
    {
        var original = Calendar.ReadOnly(new JapaneseCalendar());
        var copy = (JapaneseCalendar)original.Clone();
        var ids = copy.Eras;
        copy.TwoDigitYearMax = 200 + (x & 127);
        var d = copy.ToDateTime(1, 12, 31, 0, 0, 0, 0, ids[x & 3]);
        return copy.GetEra(d) + original.GetYear(d) + d.Year * 17
            + original.TwoDigitYearMax * 31 + copy.TwoDigitYearMax;
    }

    public static int DaylightFields(int x)
    {
        var start = new DateTime(2024, 3, 10, 2, 0, 0, DateTimeKind.Local).AddTicks(x & 7);
        var end = new DateTime(2024, 11, 3, 2, 0, 0, DateTimeKind.Utc);
        var period = new DaylightTime(start, end, TimeSpan.FromMinutes(-45));
        return period.Start.DayOfYear * 31 + period.End.Month + (int)period.Delta.TotalMinutes
            + (int)(period.Start.Ticks % 10000) + (int)period.Start.Kind * 111 + (int)period.End.Kind * 991;
    }

    public static int Forward(int x)
    {
        var a = new DateTime(2024, 3, 10, 2, 0, 0);
        var b = new DateTime(2024, 11, 3, 2, 0, 0);
        var period = new DaylightTime(a, b, TimeSpan.FromMinutes((x & 1) == 0 ? 60 : 30));
        int result = 0;
        for (int i = -90; i <= 90; i += 5)
        {
            var start = a.AddMinutes(i);
            var end = b.AddMinutes(i);
            result = result * 31 + (TimeZone.IsDaylightSavingTime(start, period) ? 1 : 0)
                + (TimeZone.IsDaylightSavingTime(end, period) ? 4 : 0);
        }
        return result;
    }

    public static int Reverse(int x)
    {
        var a = new DateTime(2024, 3, 10, 2, 0, 0);
        var b = new DateTime(2024, 11, 3, 2, 0, 0);
        var period = new DaylightTime(a, b, TimeSpan.FromMinutes((x & 1) == 0 ? -60 : -45));
        int result = 0;
        for (int i = -90; i <= 90; i += 5)
        {
            var start = a.AddMinutes(i);
            var end = b.AddMinutes(i);
            result = result * 31 + (TimeZone.IsDaylightSavingTime(start, period) ? 1 : 0)
                + (TimeZone.IsDaylightSavingTime(end, period) ? 4 : 0);
        }
        return result;
    }

    public static int Southern(int x)
    {
        var a = new DateTime(2024, 10, 1, 1, 0, 0);
        var b = new DateTime(2024, 4, 1, 2, 0, 0);
        var period = new DaylightTime(a, b, TimeSpan.FromHours(1));
        int h = x;
        for (int m = 1; m <= 12; ++m)
        {
            var d = new DateTime(2024, m, 1);
            h = h * 31 + (TimeZone.IsDaylightSavingTime(d, period) ? 1 : 0)
                + (TimeZone.IsDaylightSavingTime(DateTime.SpecifyKind(d, DateTimeKind.Utc), period) ? 8 : 0)
                + (TimeZone.IsDaylightSavingTime(DateTime.SpecifyKind(d, DateTimeKind.Local), period) ? 16 : 0);
        }
        return h;
    }

    public static int DaylightBoundary(int x)
    {
        var t = new DateTime(2024, 7, 1);
        int h = x;
        var none = new DaylightTime(DateTime.MinValue, DateTime.MaxValue, TimeSpan.Zero);
        if (TimeZone.IsDaylightSavingTime(t, none)) h += 1024;
        if (TimeZone.IsDaylightSavingTime(t, null)) h += 2048;
        try { TimeZone.IsDaylightSavingTime(t, new DaylightTime(DateTime.MaxValue, t, TimeSpan.FromTicks(1))); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "t" ? 1 : 0; }
        try { TimeZone.IsDaylightSavingTime(t, new DaylightTime(DateTime.MinValue, t, TimeSpan.FromTicks(-1))); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "t" ? 2 : 0; }
        return h;
    }

    // Host-local checks run only on Windows. Other targets exercise
    // the independent DaylightTime cases above, without claiming local APIs.
    public static int WindowsCurrent(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var z = TimeZone.CurrentTimeZone;
        int h = x;
        string a = z.StandardName;
        string b = z.DaylightName;
        for (int i = 0; i < a.Length; i++) h = h * 31 + a[i];
        for (int i = 0; i < b.Length; i++) h = h * 31 + b[i];
        return h;
    }

    public static int WindowsChanges(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var z = TimeZone.CurrentTimeZone;
        int h = x;
        for (int y = 1986; y <= 2030; y += 4)
        {
            var a = z.GetDaylightChanges(y);
            var d = new DateTime(y, 7, 12, 13, 35, 0);
            h = h * 31 + a.Start.DayOfYear + a.End.DayOfYear * 371 + (int)a.Delta.TotalMinutes
                + (int)z.GetUtcOffset(d).TotalMinutes + (z.IsDaylightSavingTime(d) ? 128 : 0)
                + (TimeZone.IsDaylightSavingTime(d, a) ? 512 : 0);
        }
        return h;
    }

    public static int WindowsConversion(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var z = TimeZone.CurrentTimeZone;
        var d = new DateTime(2024, 1 + (x & 7), 15, 11, 7, 6).AddTicks(123);
        var utc = DateTime.SpecifyKind(d, DateTimeKind.Utc);
        var local = z.ToLocalTime(utc);
        var universal = z.ToUniversalTime(local);
        return local.DayOfYear + local.Hour * 17 + local.Minute + (int)local.Kind
            + (int)(local.Ticks % 10000) + (int)universal.Kind * 31 + (universal == utc ? 8192 : 0)
            + (int)z.GetUtcOffset(utc).TotalMinutes + z.ToUniversalTime(d).Hour * 100
            + (z.ToLocalTime(local) == local ? 512 : 0) + (z.ToUniversalTime(utc) == utc ? 256 : 0);
    }

    public static int WindowsInvalid(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var z = TimeZone.CurrentTimeZone;
        int h = x;
        try { z.GetDaylightChanges(0); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 1 : 0; }
        try { z.GetDaylightChanges(10000); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 2 : 0; }
        return h;
    }
}
#pragma warning restore CS0618
