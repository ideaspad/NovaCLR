using System;
using System.Reflection;

public static class OnlyProperties
{
    private static DateOnly DaySample(int x)
    {
        if (x == 0) return new DateOnly(1, 1, 1);
        if (x == 1) return new DateOnly(9999, 12, 31);
        if (x == -1) return new DateOnly(2000, 2, 29);
        if (x == int.MinValue) return new DateOnly(1900, 2, 28);
        return DateOnly.FromDayNumber(730119);
    }

    private static long ClockTicks(int x)
    {
        if (x == 0) return 0L;
        if (x == 1) return 863999999999L;
        if (x == -1) return 1L;
        if (x == int.MinValue) return 432001234567L;
        return 36000000000L;
    }

    private static TimeOnly Clock(int x) => new TimeOnly(ClockTicks(x));

    public static int Year(int x) => DaySample(x).Year;
    public static int Month(int x) => DaySample(x).Month;
    public static int Day(int x) => DaySample(x).Day;
    public static int DayOfYear(int x) => DaySample(x).DayOfYear;
    public static int DayNumber(int x) => DaySample(x).DayNumber;
    public static int DayOfWeek(int x) => (int)DaySample(x).DayOfWeek;
    public static int Hour(int x) => Clock(x).Hour;
    public static int Minute(int x) => Clock(x).Minute;
    public static int Second(int x) => Clock(x).Second;
    public static int Millisecond(int x) => Clock(x).Millisecond;
    public static int Microsecond(int x) => Clock(x).Microsecond;
    public static int Nanosecond(int x) => Clock(x).Nanosecond;
    public static int Ticks(int x) => unchecked((int)Clock(x).Ticks);
    public static int TicksHigh(int x) => (int)(Clock(x).Ticks >> 32);
    public static int Interval(int x) => Clock(x).ToTimeSpan() == new TimeSpan(ClockTicks(x)) ? 1 : 0;
    public static int Min(int x) => DateOnly.MinValue.Year;
    public static int Max(int x) => TimeOnly.MaxValue.Nanosecond;

    public static int Reassign(int x)
    {
        var day = DaySample(x);
        int first = day.DayNumber;
        day = new DateOnly(2000, 2, 29);
        return first - day.DayNumber;
    }

    public static int RecoverDate(int x)
    {
        try
        {
            return new DateOnly(1900, 2, 29).Day;
        }
        catch (ArgumentOutOfRangeException)
        {
            return DaySample(x).Day;
        }
    }

    public static int RecoverTime(int x)
    {
        try
        {
            return new TimeOnly(864000000000L).Second;
        }
        catch (ArgumentOutOfRangeException)
        {
            return Clock(x).Second;
        }
    }

    public static int ManagedRecovery(int x)
    {
        var value = DaySample(x);
        try
        {
            return value.Month;
        }
        catch (DivideByZeroException)
        {
            // Only reached by the private fault-injection control.
            return value.DayNumber;
        }
    }

    public static int Sweep(int x)
    {
        int start = x == 0 ? 1 : x == 1 ? 2 : x == -1 ? 3 : x == int.MinValue ? 4 : 5;
        int count = 0;
        for (int year = start; year <= 9999; year += 5)
        {
            DateOnly value = new DateOnly(year, 3, 1);
            if (value.Year != year || value.Month != 3 || value.Day != 1)
                return -year;
            count++;
        }
        return count;
    }

    private static void Sites(MethodInfo entry)
    {
        byte[] il = entry.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (entry.Module.ResolveMethod(raw) is not MethodInfo target ||
                (target.DeclaringType != typeof(DateOnly) && target.DeclaringType != typeof(TimeOnly)) ||
                (!target.Name.StartsWith("get_", StringComparison.Ordinal) && target.Name != "ToTimeSpan")) continue;
            // Each recovery case reaches the second property after a throwing constructor.
            if ((entry.Name == nameof(RecoverDate) || entry.Name == nameof(RecoverTime)) && count++ == 0) continue;
            if (target.IsStatic) continue;
            if (target.GetParameters().Length != 0 || target.GetMethodBody() == null)
                throw new Exception(entry.Name);
            if (entry.Name == nameof(ManagedRecovery) && target.Name == "get_DayNumber") continue;
            string signature = Convert.ToHexString(entry.Module.ResolveSignature(raw));
            Console.Error.WriteLine($"{entry.Name}\t{entry.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t{signature}");
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(OnlyProperties).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            if (method.Name != nameof(Sweep)) Sites(method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"OnlyProperties\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
