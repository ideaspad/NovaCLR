using System;
using System.Collections.Generic;

public static class Entry
{
    private static DateOnly Day(int x) => DateOnly.FromDayNumber(
        x == int.MinValue ? 0 : x == int.MaxValue ? 3652058 : 738944 + x);

    private static TimeOnly Clock(int x) => new(
        x == int.MinValue ? 0 : x == int.MaxValue ? 863999999999L : 432000000000L + ((long)x << 32));

    public static int DayEquals(int x) => EqualityComparer<DateOnly>.Default.Equals(Day(x), Day(0)) ? 1 : 0;
    public static int ClockEquals(int x) => EqualityComparer<TimeOnly>.Default.Equals(Clock(x), Clock(0)) ? 1 : 0;
    public static int DayHash(int x) => EqualityComparer<DateOnly>.Default.GetHashCode(Day(x));
    public static int ClockHash(int x) => EqualityComparer<TimeOnly>.Default.GetHashCode(Clock(x));
    public static int DayOrder(int x) => Comparer<DateOnly>.Default.Compare(Day(x), Day(0));
    public static int ClockOrder(int x) => Comparer<TimeOnly>.Default.Compare(Clock(x), Clock(0));

    public static int Repeated(int x) =>
        ReferenceEquals(Comparer<DateOnly>.Default, Comparer<DateOnly>.Default) &&
        ReferenceEquals(EqualityComparer<TimeOnly>.Default, EqualityComparer<TimeOnly>.Default) ? x : ~x;

    public static int Distinct(int x) =>
        x ^ (ReferenceEquals(Comparer<DateOnly>.Default, Comparer<TimeOnly>.Default) ? 1 : 0) ^
            (ReferenceEquals(EqualityComparer<DateOnly>.Default, EqualityComparer<TimeOnly>.Default) ? 2 : 0) ^
            (ReferenceEquals(Comparer<TimeOnly>.Default, EqualityComparer<TimeOnly>.Default) ? 4 : 0) ^
            (ReferenceEquals(Comparer<DateOnly>.Default, EqualityComparer<DateOnly>.Default) ? 8 : 0);

    public static int Retained(int x)
    {
        var eq = EqualityComparer<DateOnly>.Default;
        var order = Comparer<TimeOnly>.Default;
        GC.Collect();
        return eq.GetHashCode(Day(x)) ^ order.Compare(Clock(0), Clock(x)) ^
            (ReferenceEquals(eq, EqualityComparer<DateOnly>.Default) ? 64 : 0) ^
            (ReferenceEquals(order, Comparer<TimeOnly>.Default) ? 32 : 0);
    }

    public static int Mixed(int x)
    {
        var day = Comparer<DateOnly>.Default;
        var clock = EqualityComparer<TimeOnly>.Default;
        return day.Compare(Day(0), Day(x)) ^
            (clock.Equals(Clock(x), Clock(0)) ? 7 : 0) ^ clock.GetHashCode(Clock(x));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [DayEquals, ClockEquals, DayHash, ClockHash, DayOrder,
            ClockOrder, Repeated, Distinct, Retained, Mixed];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
