using System;
using System.Reflection;

public static class DateStatic
{
    private static DateOnly FirstDay() => DateOnly.MinValue;
    private static DateOnly LastDay() => DateOnly.MaxValue;
    private static TimeOnly FirstTick() => TimeOnly.MinValue;
    private static TimeOnly LastTick() => TimeOnly.MaxValue;

    public static int DayBounds(int x)
    {
        DateOnly first = FirstDay();
        DateOnly last = LastDay();
        return (first == new DateOnly(1, 1, 1) ? 1 : 0) | (last == new DateOnly(9999, 12, 31) ? 2 : 0);
    }

    public static int ClockBounds(int x)
    {
        TimeOnly first = FirstTick();
        TimeOnly last = LastTick();
        return (first == new TimeOnly(0L) ? 1 : 0) | (last == new TimeOnly(863999999999L) ? 2 : 0);
    }

    public static int CompareDays(int x)
    {
        DateOnly a = x == 0 ? new DateOnly(2000, 2, 29) : x == 1 ? new DateOnly(2000, 3, 1) :
                     x == -1 ? new DateOnly(2000, 2, 28) : x < 0 ? new DateOnly(1, 1, 1) : new DateOnly(9999, 12, 31);
        DateOnly b = new DateOnly(2000, 2, 29);
        return (a == b ? 1 : 0) | (a != b ? 2 : 0) | (a < b ? 4 : 0) |
               (a <= b ? 8 : 0) | (a > b ? 16 : 0) | (a >= b ? 32 : 0);
    }

    private static TimeOnly Clock(int x)
    {
        if (x == 0) return new TimeOnly(432000000000L);
        if (x == 1) return new TimeOnly(432000000001L);
        if (x == -1) return new TimeOnly(431999999999L);
        return x < 0 ? new TimeOnly(0L) : new TimeOnly(863999999999L);
    }

    public static int CompareClocks(int x)
    {
        TimeOnly a = Clock(x);
        TimeOnly b = Clock(0);
        return (a == b ? 1 : 0) | (a != b ? 2 : 0) | (a < b ? 4 : 0) |
               (a <= b ? 8 : 0) | (a > b ? 16 : 0) | (a >= b ? 32 : 0);
    }

    private static TimeSpan Difference(TimeOnly left, TimeOnly right) => left - right;
    public static int DifferenceLow(int x) => unchecked((int)Difference(Clock(x), Clock(0)).Ticks);
    public static int DifferenceHigh(int x) => (int)(Difference(Clock(x), Clock(0)).Ticks >> 32);

    private static void Sites(string entry, MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (il[i + 4] == 6 && method.Module.ResolveMethod(raw) is MethodInfo helper &&
                helper.DeclaringType == typeof(DateStatic))
            {
                Sites(entry, helper);
                i += 4;
                continue;
            }
            if (il[i + 4] != 0x0A || method.Module.ResolveMethod(raw) is not MethodInfo target ||
                (target.DeclaringType != typeof(DateOnly) && target.DeclaringType != typeof(TimeOnly))) continue;
            if (!target.IsStatic || target.GetMethodBody() == null) throw new Exception(target.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(raw));
            Console.Error.WriteLine($"{entry}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t{signature}");
            i += 4;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(DateStatic).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method.Name, method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateStatic\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
