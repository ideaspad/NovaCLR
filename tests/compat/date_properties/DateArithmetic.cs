using System;
using System.Reflection;

public static class DateArithmetic
{
    public static int Days(int x)
    {
        DateOnly day = x == int.MinValue ? new DateOnly(9999, 12, 31) :
                       x == int.MaxValue ? new DateOnly(1, 1, 1) : new DateOnly(2000, 2, 29);
        int offset = x == int.MinValue ? -3652058 : x == int.MaxValue ? 3652058 : x;
        return day.AddDays(offset).DayNumber;
    }

    public static int Overflow(int x)
    {
        DateOnly day = x > 0 ? new DateOnly(9999, 12, 31) : new DateOnly(1, 1, 1);
        try
        {
            return day.AddDays(x == 0 ? -2 : x).DayNumber;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (error.ParamName != "value" || error.ActualValue != null) return 1;
            return error.Message == "Value to add was out of range. (Parameter 'value')" ? -1 : 2;
        }
    }

    private static long Add(int x)
    {
        var clock = new TimeOnly(x > 0 ? 863999999999L : 0L);
        long delta = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x;
        return clock.Add(new TimeSpan(delta)).Ticks;
    }

    private static long Hours(int x)
    {
        var clock = new TimeOnly(123456789012L);
        return clock.AddHours(x == int.MinValue ? -49.875 : x == int.MaxValue ? 49.875 : x * 0.125).Ticks;
    }

    private static long Minutes(int x)
    {
        var clock = new TimeOnly(863999999999L);
        return clock.AddMinutes(x == int.MinValue ? -1441.25 : x == int.MaxValue ? 1441.25 : x * 0.000000003).Ticks;
    }

    public static int AddLow(int x) => unchecked((int)Add(x));
    public static int AddHigh(int x) => (int)(Add(x) >> 32);
    public static int HoursLow(int x) => unchecked((int)Hours(x));
    public static int HoursHigh(int x) => (int)(Hours(x) >> 32);
    public static int MinutesLow(int x) => unchecked((int)Minutes(x));
    public static int MinutesHigh(int x) => (int)(Minutes(x) >> 32);

    private static void Sites(string entry, MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (il[i + 4] == 6 && method.Module.ResolveMethod(raw) is MethodInfo helper &&
                helper.DeclaringType == typeof(DateArithmetic))
            {
                Sites(entry, helper);
                i += 4;
                continue;
            }
            if (il[i + 4] != 0x0A || method.Module.ResolveMethod(raw) is not MethodInfo target ||
                (target.DeclaringType != typeof(DateOnly) && target.DeclaringType != typeof(TimeOnly)) ||
                !target.Name.StartsWith("Add", StringComparison.Ordinal)) continue;
            if (target.IsStatic || target.GetMethodBody() == null) throw new Exception(target.Name);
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
        foreach (var method in typeof(DateArithmetic).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method.Name, method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateArithmetic\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
