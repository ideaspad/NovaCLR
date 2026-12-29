using System;

public static class Entry
{
    // Distinct fields catch high-word loss and mismatched date/clock projections.
    private static DateOnly Day(int x) => DateOnly.FromDayNumber(
        x == int.MinValue ? 0 : x == int.MaxValue ? 3652058 : 738944 + x);
    private static TimeOnly Clock(int x) => new TimeOnly(
        x == int.MinValue ? 0 : x == int.MaxValue ? 863999999999L : 432000000000L + ((long)x << 32));
    private static DateTimeKind Kind(int x) =>
        x > 0 ? DateTimeKind.Local : x < 0 ? DateTimeKind.Utc : DateTimeKind.Unspecified;

    public static int Combine(int x) => (int)Day(x).ToDateTime(Clock(x), Kind(x)).Kind;
    public static int CombineBits(int x)
    {
        long ticks = Day(x).ToDateTime(Clock(x), Kind(x)).Ticks;
        return unchecked((int)(ticks ^ (ticks >> 32)));
    }
    public static int SplitDay(int x) => DateOnly.FromDateTime(Day(x).ToDateTime(Clock(x), Kind(x))).DayNumber;
    public static int SplitClock(int x) =>
        unchecked((int)(TimeOnly.FromDateTime(Day(x).ToDateTime(Clock(x), Kind(x))).Ticks >> 32));
    public static int Specify(int x) => (int)DateTime.SpecifyKind(Day(x).ToDateTime(Clock(x)), Kind(x)).Kind;
    public static int InvalidKind(int x)
    {
        try { return (int)Day(x).ToDateTime(Clock(x), (DateTimeKind)x).Kind; }
        catch (ArgumentException error) { return -error.ParamName.Length; }
    }

    public static int DaySame(int x) => Day(x).Equals(Day(0)) ? 1 : 0;
    public static int ClockSame(int x) => Clock(x).Equals(Clock(0)) ? 1 : 0;
    public static int DayOrder(int x) => Day(x).CompareTo(Day(0));
    public static int ClockOrder(int x) => Clock(x).CompareTo(Clock(0));
    public static int DayBox(int x) => Day(x).Equals((object)Day(0)) ? 1 : 0;
    public static int ClockBox(int x) => Clock(x).Equals((object)Clock(0)) ? 1 : 0;
    public static int DayMiss(int x) => Day(x).Equals((object)Clock(x)) ? 1 : 0;
    public static int ClockMiss(int x) => Clock(x).Equals((object)Day(x)) ? 1 : 0;
    public static int DayBoxOrder(int x) => Day(x).CompareTo((object)Day(0));
    public static int ClockBoxOrder(int x) => Clock(x).CompareTo((object)Clock(0));
    public static int DayNull(int x) => Day(x).CompareTo(null);
    public static int ClockNull(int x) => Clock(x).CompareTo(null);
    public static int DayWrong(int x)
    {
        try { return Day(x).CompareTo((object)Clock(x)); }
        catch (ArgumentException error) { return error.Message.Length; }
    }
    public static int ClockWrong(int x)
    {
        try { return Clock(x).CompareTo((object)Day(x)); }
        catch (ArgumentException error) { return error.Message.Length; }
    }

    public static int Hashes(int x) => Day(x).GetHashCode() ^ Clock(x).GetHashCode();
    public static int NullEquals(int x) => (Day(x).Equals(null) ? 1 : 0) | (Clock(x).Equals(null) ? 2 : 0);
    public static int Retained(int x)
    {
        var day = Day(x);
        var clock = Clock(x);
        object first = day;
        object second = clock;
        int a = day.CompareTo((object)Day(0)), b = clock.CompareTo((object)Clock(0));
        return day.Equals(first) && clock.Equals(second) ? a * 10 + b : 117;
    }

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        foreach (var run in new Converter<int, int>[] {
            Combine, CombineBits, SplitDay, SplitClock, Specify, InvalidKind, DaySame, ClockSame, DayOrder,
            ClockOrder, DayBox, ClockBox, DayMiss, ClockMiss, DayBoxOrder, ClockBoxOrder, DayNull, ClockNull,
            DayWrong, ClockWrong, Hashes, NullEquals, Retained })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
