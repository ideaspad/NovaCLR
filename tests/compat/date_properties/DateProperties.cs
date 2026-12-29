using System;
using System.Reflection;

public static class DateProperties
{
    private static DateTime Sample(int x)
    {
        if (x == 0) return new DateTime(0L, DateTimeKind.Unspecified);
        if (x == 1) return new DateTime(3155378975999999999L, DateTimeKind.Local);
        if (x == -1) return new DateTime(630874244967891234L, DateTimeKind.Utc);
        if (x == int.MinValue) return new DateTime(599317055999999999L, DateTimeKind.Unspecified);
        return new DateTime(863999999999L, DateTimeKind.Utc);
    }

    public static int Year(int x) => Sample(x).Year;
    public static int Kind(int x) => (int)Sample(x).Kind;
    public static int Ticks(int x) => unchecked((int)Sample(x).Ticks);
    public static int TicksHigh(int x) => (int)(Sample(x).Ticks >> 32);
    public static int Day(int x) => Sample(x).Day;
    public static int Month(int x) => Sample(x).Month;
    public static int DayOfWeek(int x) => (int)Sample(x).DayOfWeek;
    public static int DayOfYear(int x) => Sample(x).DayOfYear;
    public static int Hour(int x) => Sample(x).Hour;
    public static int Minute(int x) => Sample(x).Minute;
    public static int Second(int x) => Sample(x).Second;
    public static int Millisecond(int x) => Sample(x).Millisecond;
    public static int Microsecond(int x) => Sample(x).Microsecond;
    public static int Nanosecond(int x) => Sample(x).Nanosecond;
    public static int TimeOfDay(int x) => unchecked((int)Sample(x).TimeOfDay.Ticks);
    public static int TimeOfDayHigh(int x) => (int)(Sample(x).TimeOfDay.Ticks >> 32);
    public static int Date(int x) => unchecked((int)Sample(x).Date.Ticks);
    public static int DateKind(int x) => (int)Sample(x).Date.Kind;
    public static int StaticMin(int x) => DateTime.MinValue.Year;
    public static int StaticMax(int x) => DateTime.MaxValue.Day;
    private static int ReadArgument(DateTime value) => value.Hour;
    public static int Argument(int x) => ReadArgument(Sample(x));

    private static TimeSpan Duration(int x)
    {
        if (x == 0) return new TimeSpan(0L);
        if (x == 1) return new TimeSpan(long.MaxValue);
        if (x == -1) return new TimeSpan(long.MinValue);
        if (x == int.MinValue) return new TimeSpan(-1001234567899L);
        return new TimeSpan(1001234567899L);
    }

    public static int DurationTicks(int x) => unchecked((int)Duration(x).Ticks);
    public static int DurationTicksHigh(int x) => (int)(Duration(x).Ticks >> 32);
    public static int DurationDays(int x) => Duration(x).Days;
    public static int DurationHours(int x) => Duration(x).Hours;
    public static int DurationMinutes(int x) => Duration(x).Minutes;
    public static int DurationSeconds(int x) => Duration(x).Seconds;
    public static int DurationMilliseconds(int x) => Duration(x).Milliseconds;
    public static int DurationMicroseconds(int x) => Duration(x).Microseconds;
    public static int DurationNanoseconds(int x) => Duration(x).Nanoseconds;
    public static int DurationMax(int x) => TimeSpan.MaxValue.Hours;

    public static int DurationArray(int x)
    {
        TimeSpan[] values = [Duration(x)];
        return values[0].Microseconds;
    }

    public static int DurationSpan(int x)
    {
        TimeSpan[] values = [Duration(x)];
        Span<TimeSpan> span = values;
        return span[0].Seconds;
    }

    public static int DurationReadOnly(int x)
    {
        TimeSpan[] values = [Duration(x)];
        ReadOnlySpan<TimeSpan> span = values;
        return span[0].Milliseconds;
    }

    public static int Recover(int x)
    {
        try
        {
            return new DateTime(-1L).Year;
        }
        catch (ArgumentOutOfRangeException)
        {
            return Sample(x).Year;
        }
    }

    public static int Reassign(int x)
    {
        DateTime value = Sample(x);
        int first = value.DayOfYear;
        value = new DateTime(2000, 2, 29);
        return first * 1000 + value.DayOfYear;
    }

    private static int Bits(double value) => unchecked((int)BitConverter.DoubleToInt64Bits(value));
    private static int High(double value) => (int)(BitConverter.DoubleToInt64Bits(value) >> 32);

    public static int DurationTotalDays(int x) => Bits(Duration(x).TotalDays);
    public static int DurationTotalHours(int x) => Bits(Duration(x).TotalHours);
    public static int DurationTotalMinutes(int x) => Bits(Duration(x).TotalMinutes);
    public static int DurationTotalSeconds(int x) => Bits(Duration(x).TotalSeconds);
    public static int DurationTotalMilliseconds(int x) => Bits(Duration(x).TotalMilliseconds);
    public static int DurationTotalMicroseconds(int x) => Bits(Duration(x).TotalMicroseconds);
    public static int DurationTotalNanoseconds(int x) => Bits(Duration(x).TotalNanoseconds);
    public static int DurationTotalDaysHigh(int x) => High(Duration(x).TotalDays);
    public static int DurationTotalHoursHigh(int x) => High(Duration(x).TotalHours);
    public static int DurationTotalMinutesHigh(int x) => High(Duration(x).TotalMinutes);
    public static int DurationTotalSecondsHigh(int x) => High(Duration(x).TotalSeconds);
    public static int DurationTotalMillisecondsHigh(int x) => High(Duration(x).TotalMilliseconds);
    public static int DurationTotalMicrosecondsHigh(int x) => High(Duration(x).TotalMicroseconds);
    public static int DurationTotalNanosecondsHigh(int x) => High(Duration(x).TotalNanoseconds);

    // The five inputs partition all valid Gregorian years. This longer
    // differential runs on the plain host only, separately from the trace.
    public static int Sweep(int x)
    {
        int start = x == 0 ? 1 : x == 1 ? 2 : x == -1 ? 3 : x == int.MinValue ? 4 : 5;
        int count = 0;
        for (int year = start; year <= 9999; year += 5)
        {
            DateTime value = new DateTime(year, 3, 1);
            if (value.Year != year || value.Month != 3 || value.Day != 1)
                return -year;
            count++;
        }
        return count;
    }

    private static void Sites(MethodInfo entry)
    {
        var method = entry.Name == nameof(Argument) ? typeof(DateProperties).GetMethod(
            nameof(ReadArgument), BindingFlags.Static | BindingFlags.NonPublic) : entry;
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (method.Module.ResolveMethod(raw) is not MethodInfo target ||
                (target.DeclaringType != typeof(DateTime) && target.DeclaringType != typeof(TimeSpan)) ||
                !target.Name.StartsWith("get_", StringComparison.Ordinal)) continue;
            // The first call is unreachable after the throwing constructor.
            if (entry.Name == nameof(Recover) && count++ == 0) continue;
            if (target.IsStatic || target.GetParameters().Length != 0 || target.GetMethodBody() == null)
                throw new Exception(method.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(raw));
            Console.Error.WriteLine($"{entry.Name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t{signature}");
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(DateProperties).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            if (method.Name != nameof(Sweep)) Sites(method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateProperties\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
