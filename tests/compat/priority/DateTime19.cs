#nullable disable
using System;
using System.Globalization;

public static class DateTime19Cases
{
    public static int Arithmetic(int x)
    {
        var start = new DateTime(2000, 2, 28, 12, 0, 0, DateTimeKind.Utc);
        double n = x < 0 ? -1.25 : x > 0 ? 1.25 : 0.375;
        var end = start.AddDays(n).AddHours(-n).AddMinutes(n).AddSeconds(-n)
                       .AddMilliseconds(n).AddMicroseconds(-n);
        if (end.Kind != start.Kind) return -1;
        var span = new TimeSpan(1, 2, 3, 4, 5, 6);
        if (end - span + span != end || (end + span).Subtract(end) != span) return -2;
        return (int)(end - start).Ticks ^ end.Day;
    }

    public static int Precision(int x)
    {
        double n = x < 0 ? -4567.123456789 : 4567.123456789;
        var date = DateTime.UnixEpoch.AddDays(n);
        date = date.AddSeconds(n / 3).AddMicroseconds(n / 7);
        return (int)(date.Ticks ^ (date.Ticks >> 32));
    }

    public static int ArithmeticErrors(int x)
    {
        int count = 0;
        try { _ = DateTime.MaxValue.AddMicroseconds(0.1); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = DateTime.MinValue.AddSeconds(-1); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = DateTime.UnixEpoch.AddHours(double.PositiveInfinity); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = DateTime.UnixEpoch.AddDays(double.NaN); }
        catch (ArgumentOutOfRangeException) { ++count; }
        return count ^ x;
    }

    public static int Ole(int x)
    {
        double n = x < 0 ? -12345.625 : x == 0 ? -0.125 : 45678.125;
        var date = DateTime.FromOADate(n);
        var copy = DateTime.FromOADate(date.ToOADate());
        if (date.Kind != DateTimeKind.Unspecified || date != copy) return -1;
        if (DateTime.MinValue.ToOADate() != 0 || new DateTime(1, 1, 1, 6, 0, 0).ToOADate() != 0.25) return -2;
        return date.Year * 10000 + date.Month * 100 + date.Day + (int)copy.TimeOfDay.Ticks;
    }

    public static int OleErrors(int x)
    {
        int count = 0;
        try { _ = DateTime.FromOADate(-657435.0); }
        catch (ArgumentException) { ++count; }
        try { _ = DateTime.FromOADate(2958466.0); }
        catch (ArgumentException) { ++count; }
        try { _ = DateTime.FromOADate(double.NaN); }
        catch (ArgumentException) { ++count; }
        try { _ = new DateTime(99, 12, 31).ToOADate(); }
        catch (OverflowException) { ++count; }
        return count ^ x;
    }

    public static int Formats(int x)
    {
        var date = new DateTime(2024, 2, 29, 23, 59, 58, 456, 123, DateTimeKind.Utc).AddTicks(7);
        if (date.ToString("O") != "2024-02-29T23:59:58.4561237Z") return -1;
        if (date.ToString("s") != "2024-02-29T23:59:58") return -2;
        if (date.ToString("u") != "2024-02-29 23:59:58Z") return -3;
        if (date.ToString("R") != "Thu, 29 Feb 2024 23:59:58 GMT") return -4;
        if (date.ToString("yyyyMMdd HH:mm:ss.fff", CultureInfo.InvariantCulture) != "20240229 23:59:58.456") return -5;
        if (date.ToString(CultureInfo.InvariantCulture) != "02/29/2024 23:59:58") return -6;
        return date.AddTicks(x).ToString("o").Length ^ x;
    }

    public static int Exact(int x)
    {
        var date = new DateTime(2000, 2, 29, 1, 2, 3, DateTimeKind.Utc).AddTicks(x);
        string input = date.ToString("O", CultureInfo.InvariantCulture);
        var copy = DateTime.ParseExact(input, "O", CultureInfo.InvariantCulture, DateTimeStyles.RoundtripKind);
        if (date.Ticks != copy.Ticks || date.Kind != copy.Kind) return -1;
        var day = DateTime.ParseExact("20000229", "yyyyMMdd", CultureInfo.InvariantCulture);
        return (int)copy.TimeOfDay.Ticks ^ day.DayOfYear;
    }

    public static int TryExact(int x)
    {
        string text = x < 0 ? "1900-02-29" : x == 0 ? null : "2000-02-29";
        DateTime date = DateTime.UnixEpoch;
        bool success = DateTime.TryParseExact(text, "yyyy-MM-dd", CultureInfo.InvariantCulture,
                                              DateTimeStyles.None, out date);
        if (!success && date.Ticks != 0) return -1;
        bool malformed = DateTime.TryParseExact("2024-01-01", "yyyy-MM-dd'", CultureInfo.InvariantCulture,
                                                DateTimeStyles.None, out var invalid);
        if (malformed || invalid.Ticks != 0) return -2;
        return success ? date.DayOfYear : date.Year;
    }

    public static int InvalidFormat(int x)
    {
        int count = 0;
        try { _ = DateTime.UnixEpoch.ToString("Q", CultureInfo.InvariantCulture); }
        catch (FormatException) { ++count; }
        try { _ = DateTime.ParseExact("2024-04-31", "yyyy-MM-dd", CultureInfo.InvariantCulture); }
        catch (FormatException) { ++count; }
        try { _ = DateTime.ParseExact(null, "s", CultureInfo.InvariantCulture); }
        catch (ArgumentNullException) { ++count; }
        return count ^ x;
    }
}
