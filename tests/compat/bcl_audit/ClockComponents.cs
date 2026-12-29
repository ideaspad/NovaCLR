using System;

public static class Entry
{
    private const long Last = TimeSpan.TicksPerDay - 1;
    private static TimeOnly Clock(int x) =>
        new TimeOnly(x == 0 ? 0L : x == 1 ? Last : x == -1 ? 1234L :
                     x == int.MinValue ? 452967891234L : 863998765432L);

    private static TimeSpan Step(int x) =>
        new TimeSpan(x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue :
                     x == -1 ? -1235L : x);

    private static TimeOnly Point(int x) =>
        new TimeOnly(x == 0 ? 1000L : x == 1 ? 10000L : x == -1 ? 0L :
                     x == int.MinValue ? 5000L : Last);

    private static TimeOnly Shift(int x, out int days) => Clock(x).Add(Step(x), out days);

    public static int Days(int x)
    {
        int days = 12345;
        Shift(x, out days);
        return days;
    }

    public static int SameClock(int x)
    {
        var time = Shift(x, out int days);
        var direct = Clock(x).Add(Step(x));
        return time.Ticks == direct.Ticks ? days : int.MinValue;
    }

    public static int Within(int x) => Point(x).IsBetween(new TimeOnly(1000L), new TimeOnly(10000L)) ? 1 : 0;
    public static int Across(int x) => Point(x).IsBetween(new TimeOnly(10000L), new TimeOnly(1000L)) ? 1 : 0;
    public static int Empty(int x) => Point(x).IsBetween(new TimeOnly(1000L), new TimeOnly(1000L)) ? 1 : 0;
    public static int Shifted(int x) =>
        Shift(x, out _).IsBetween(new TimeOnly(Last), new TimeOnly(1L)) ? 1 : 0;

    public static int Pair(int x)
    {
        Shift(x, out _).Deconstruct(out int h, out int m);
        return h * 100 + m;
    }

    public static int Triple(int x)
    {
        Shift(x, out _).Deconstruct(out int h, out int m, out int s);
        return h * 10000 + m * 100 + s;
    }

    public static int Millis(int x)
    {
        Shift(x, out _).Deconstruct(out int h, out int m, out int s, out int ms);
        return (h * 3600 + m * 60 + s) * 1000 + ms;
    }

    public static int Micros(int x)
    {
        Shift(x, out _).Deconstruct(out int h, out int m, out int s, out int ms, out int us);
        return unchecked(((h * 3600 + m * 60 + s) * 1000 + ms) * 31 + us);
    }

    public static int LastPair(int x)
    {
        var time = Clock(x);
        int last;
        time.Deconstruct(out last, out last);
        return last;
    }

    public static int LastTriple(int x)
    {
        var time = Clock(x);
        int last;
        time.Deconstruct(out last, out last, out last);
        return last;
    }

    public static int LastMillis(int x)
    {
        var time = Clock(x);
        int last;
        time.Deconstruct(out last, out last, out last, out last);
        return last;
    }

    public static int LastMicros(int x)
    {
        var time = Clock(x);
        int last;
        time.Deconstruct(out last, out last, out last, out last, out last);
        return last;
    }

    public static int Forward(int x)
    {
        var time = Shift(x, out int days);
        int prior = days;
        time.Deconstruct(out days, out int m, out int s, out int ms, out days);
        return unchecked(prior * 31 + days + m + s + ms);
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            Days, SameClock, Within, Across, Empty, Shifted, Pair, Triple, Millis, Micros,
            LastPair, LastTriple, LastMillis, LastMicros, Forward
        ];
        foreach (var fn in methods)
            Console.WriteLine($"Entry\t{fn.Method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, fn)));
    }
}
