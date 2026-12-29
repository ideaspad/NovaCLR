using System;
using System.Reflection;

public static class OffsetProperties
{
    private static DateTimeOffset Sample(int x)
    {
        if (x == 0) return default;
        if (x == 1) return DateTimeOffset.MaxValue;
        if (x == -1) return new DateTimeOffset(630873804345678901L, new TimeSpan(504000000000L));
        if (x == int.MinValue) return new DateTimeOffset(599317055999999999L, new TimeSpan(-504000000000L));
        return new DateTimeOffset(621355769999999999L, new TimeSpan(-198000000000L));
    }

    public static int Year(int x) => Sample(x).Year;
    public static int Month(int x) => Sample(x).Month;
    public static int Day(int x) => Sample(x).Day;
    public static int DayOfYear(int x) => Sample(x).DayOfYear;
    public static int Hour(int x) => Sample(x).Hour;
    public static int Minute(int x) => Sample(x).Minute;
    public static int Second(int x) => Sample(x).Second;
    public static int Millisecond(int x) => Sample(x).Millisecond;
    public static int Microsecond(int x) => Sample(x).Microsecond;
    public static int Nanosecond(int x) => Sample(x).Nanosecond;
    public static int TotalOffsetMinutes(int x) => Sample(x).TotalOffsetMinutes;
    public static int DayOfWeek(int x) => (int)Sample(x).DayOfWeek;
    public static int WallKind(int x) => (int)Sample(x).DateTime.Kind;
    public static int UtcKind(int x) => (int)Sample(x).UtcDateTime.Kind;

    public static int WallLow(int x) => unchecked((int)Sample(x).DateTime.Ticks);
    public static int WallHigh(int x) => (int)(Sample(x).DateTime.Ticks >> 32);

    public static int UtcLow(int x) => unchecked((int)Sample(x).UtcDateTime.Ticks);
    public static int UtcHigh(int x) => (int)(Sample(x).UtcDateTime.Ticks >> 32);

    public static int DateLow(int x) => unchecked((int)Sample(x).Date.Ticks);
    public static int DateHigh(int x) => (int)(Sample(x).Date.Ticks >> 32);

    public static int OffsetLow(int x) => unchecked((int)Sample(x).Offset.Ticks);
    public static int OffsetHigh(int x) => (int)(Sample(x).Offset.Ticks >> 32);

    public static int TimeOfDayLow(int x) => unchecked((int)Sample(x).TimeOfDay.Ticks);
    public static int TimeOfDayHigh(int x) => (int)(Sample(x).TimeOfDay.Ticks >> 32);

    public static int LocalTicksLow(int x) => unchecked((int)Sample(x).Ticks);
    public static int LocalTicksHigh(int x) => (int)(Sample(x).Ticks >> 32);

    public static int UtcTicksLow(int x) => unchecked((int)Sample(x).UtcTicks);
    public static int UtcTicksHigh(int x) => (int)(Sample(x).UtcTicks >> 32);

    public static int SecondsLow(int x) => unchecked((int)Sample(x).ToUnixTimeSeconds());
    public static int SecondsHigh(int x) => (int)(Sample(x).ToUnixTimeSeconds() >> 32);

    public static int MillisecondsLow(int x) => unchecked((int)Sample(x).ToUnixTimeMilliseconds());
    public static int MillisecondsHigh(int x) => (int)(Sample(x).ToUnixTimeMilliseconds() >> 32);

    public static int Reassign(int x)
    {
        var value = Sample(x);
        var copy = value;
        value = Sample(-1);
        return copy.TotalOffsetMinutes * 31 + value.Hour;
    }

    public static int Constants(int x) =>
        unchecked((int)(DateTimeOffset.UnixEpoch.UtcTicks ^ DateTimeOffset.MaxValue.Ticks) + x);

    private static void Sites(MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            if (method.Module.ResolveMethod(token) is not MethodInfo target ||
                target.DeclaringType != typeof(DateTimeOffset)) continue;
            if (target.IsStatic || target.GetParameters().Length != 0 || target.GetMethodBody() == null)
                throw new Exception(target.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(token));
            Console.Error.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t{signature}");
            i += 4;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(OffsetProperties).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"OffsetProperties\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
