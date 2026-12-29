using System;

public static class Entry
{
    private static DateOnly Leap() => new DateOnly(2000, 2, 29);
    private static DateOnly Last() => new DateOnly(2024, 1, 31);
    private static DateOnly Edge(int x) =>
        x < 0 ? DateOnly.MinValue : DateOnly.MaxValue;
    private static int Change(int x) =>
        x == int.MinValue ? -13 : x == int.MaxValue ? 13 : x;
    private static DateTimeKind Kind(int x) =>
        x == 0 ? DateTimeKind.Unspecified : x < 0 ? DateTimeKind.Utc : DateTimeKind.Local;
    private static DateTime At(int x) => new DateTime(638447615999999999L, Kind(x));
    private static TimeSpan Delta(int x) => TimeSpan.FromTicks(x);
    private static int Stamp(DateTime value)
    {
        long bits = value.Ticks;
        return unchecked((int)(bits ^ (bits >> 32)) + 31 * (int)value.Kind);
    }

    public static int Original(int x) => DateOnly.FromDayNumber(
        x == int.MinValue ? 0 : x == int.MaxValue ? 3652058 : 730178 + x).DayNumber;
    public static int Days(int x) => Leap().AddDays(Change(x)).DayNumber;
    public static int Months(int x) => Last().AddMonths(Change(x)).DayNumber;
    public static int Years(int x) => Leap().AddYears(Change(x)).DayNumber;
    public static int Centuries(int x) => Leap().AddYears(Change(x) * 100).DayNumber;
    public static int Rollover(int x) => Last().AddMonths(Change(x) * 12 - 1).AddDays(1).DayNumber;
    public static int NearLimit(int x) => Edge(x).AddMonths(-Change(x)).AddYears(-Change(x)).DayNumber;
    public static int InvalidDay(int x)
    {
        try { return Edge(x).AddDays(x).DayNumber; }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int InvalidMonth(int x)
    {
        try { return Edge(x).AddMonths(x).DayNumber; }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int InvalidYear(int x)
    {
        try { return Edge(x).AddYears(x).DayNumber; }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int Combine(int x)
    {
        DateOnly moved = Leap().AddYears(Change(x));
        var result = moved.ToDateTime(new TimeOnly(863999999999L), Kind(x));
        return Stamp(result);
    }
    public static int MonthTicks(int x) => Stamp(At(x).AddMonths(Change(x)));
    public static int YearTicks(int x) => Stamp(At(x).AddYears(Change(x)));
    public static int TickShift(int x) => Stamp(At(x).AddTicks(x));
    public static int ClockShift(int x) => Stamp(At(x).Add(Delta(x)));
    public static int ClockBack(int x) => Stamp(At(x).Subtract(Delta(x)));
    public static int Elapsed(int x) => (int)At(x).Subtract(At(x).AddTicks(x)).Ticks;
    public static int Plus(int x) => Stamp(At(x) + Delta(x));
    public static int Minus(int x) => Stamp(At(x) - Delta(x));
    public static int Difference(int x) => (int)(At(x).AddTicks(x) - At(x)).Ticks;
    public static int CrossMidnight(int x) =>
        DateOnly.FromDateTime(At(x).AddTicks(Change(x))).DayNumber;
    public static int ClockOnly(int x) =>
        unchecked((int)TimeOnly.FromDateTime(At(x).AddTicks(Change(x))).Ticks);
    public static int InvalidTicks(int x)
    {
        var value = new DateTime(x < 0 ? 0 : 3155378975999999999L, Kind(x));
        try { return Stamp(value.AddTicks(x)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int InvalidSpan(int x)
    {
        var value = new DateTime(x < 0 ? 3155378975999999999L : 0, Kind(x));
        try { return Stamp(value - Delta(x)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int Parts(int x)
    {
        var shifted = Last().AddMonths(Change(x));
        shifted.Deconstruct(out int year, out int month, out int day);
        return year * 10000 + month * 100 + day;
    }
    public static int Aliased(int x)
    {
        var value = Leap().AddYears(Change(x));
        int part;
        value.Deconstruct(out part, out part, out part);
        return part;
    }
    public static int MonthLimit(int x)
    {
        int months = x == int.MinValue ? -120001 : x == int.MaxValue ? 120001 : x * 120000;
        try { return Stamp(At(x).AddMonths(months)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int YearLimit(int x)
    {
        int years = x == int.MinValue ? -10001 : x == int.MaxValue ? 10001 : x * 10000;
        try { return Stamp(At(x).AddYears(years)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int DurationLimit(int x)
    {
        long ticks = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x;
        try { return Stamp(At(x).Add(TimeSpan.FromTicks(ticks))); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }
    public static int Epoch(int x)
    {
        var value = DateOnly.FromDayNumber(0).AddYears(1999 + Change(x));
        value.Deconstruct(out int year, out int month, out int day);
        return year * 10000 + month * 100 + day;
    }

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        foreach (var run in new Converter<int, int>[] {
            Original, Days, Months, Years, Centuries, Rollover,
            NearLimit, InvalidDay, InvalidMonth, InvalidYear, Combine, MonthTicks,
            YearTicks, TickShift, ClockShift, ClockBack, Elapsed, Plus,
            Minus, Difference, CrossMidnight, ClockOnly, InvalidTicks, InvalidSpan,
            Parts, Aliased, MonthLimit, YearLimit, DurationLimit, Epoch })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
