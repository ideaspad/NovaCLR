using System;
using System.Reflection;

public static class DateConstruction
{
    private static int Year(int x) => x == 0 ? 1 : x == 1 ? 9999 : x == -1 ? 2000 :
                                       x == int.MinValue ? 1900 : 2024;
    private static int Hour(int x) => x == 0 ? 0 : x == 1 ? 23 : x == -1 ? 12 :
                                       x == int.MinValue ? 1 : 15;
    private static DateOnly NewDate(int x) => new DateOnly(Year(x), 3, 1);
    private static TimeOnly NewClock(int x) => new TimeOnly(Hour(x), 59, 58, 123, 456);

    public static int Date(int x)
    {
        var date = new DateOnly(Year(x), x == 0 ? 1 : x == 1 ? 12 : 2,
                                x == 0 ? 1 : x == 1 ? 31 : x == int.MinValue ? 28 : 29);
        return date.DayNumber;
    }

    public static int NewDateResult(int x) => NewDate(x).DayNumber;

    public static int Clock2(int x)
    {
        var t = new TimeOnly(Hour(x), 59);
        return (int)(t.Ticks >> 32);
    }

    public static int Clock3(int x)
    {
        var t = new TimeOnly(Hour(x), 37, 58);
        return unchecked((int)t.Ticks);
    }

    public static int Clock4(int x)
    {
        var t = new TimeOnly(Hour(x), 1, 2, 999);
        return unchecked((int)t.Ticks);
    }

    public static int Clock5(int x)
    {
        var t = new TimeOnly(Hour(x), 59, 58, 123, 456);
        return unchecked((int)t.Ticks);
    }

    public static int NewClockResult(int x) => (int)(NewClock(x).Ticks >> 32);

    public static int ClockTicks(int x)
    {
        long ticks = x == -1 ? 863999999999L : x == 0 ? 0L : x == 1 ? 1L :
                     x == int.MinValue ? 1L << 32 : 123456789012L;
        var t = new TimeOnly(ticks);
        return unchecked((int)t.Ticks) ^ (int)(t.Ticks >> 32);
    }

    public static int InvalidDate(int x)
    {
        try
        {
            var day = new DateOnly(x == 0 ? 0 : x == 1 ? 10000 : x == -1 ? 1900 : 2000,
                                   x == int.MaxValue ? 13 : 2, x == int.MinValue ? 30 : 29);
            return day.DayNumber;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (error.ParamName != null || error.ActualValue != null) return 1;
            return -error.Message.Length;
        }
    }

    public static int InvalidClock(int x)
    {
        try
        {
            var t = new TimeOnly(x == 0 ? 24 : x == -1 ? -1 : 0, x == 1 ? 60 : 0,
                                 x == int.MinValue ? -1 : x == int.MaxValue ? 60 : 0);
            return t.Hour;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (error.ParamName != null || error.ActualValue != null) return 1;
            return -error.Message.Length;
        }
    }

    public static int InvalidFraction(int x)
    {
        try
        {
            var t = new TimeOnly(23, 59, 59, x > 0 ? 1000 : 0, x == 0 ? 1000 : x);
            return t.Hour;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (error.ParamName != (x > 0 ? "millisecond" : "microsecond") || error.ActualValue != null)
                return 1;
            return -error.Message.Length;
        }
    }

    public static int Recover(int x)
    {
        var old = new TimeOnly(Hour(x), 1, 2);
        try
        {
            old = new TimeOnly(x == 0 ? 864000000000L : -1L);
            return -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName == "ticks" ? old.Hour : -2;
        }
    }

    private static void Sites(string entry, MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 && il[i] != 0x73) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (il[i + 4] == 6 && method.Module.ResolveMethod(raw) is MethodInfo helper &&
                helper.DeclaringType == typeof(DateConstruction))
            {
                Sites(entry, helper);
                i += 4;
                continue;
            }
            if (il[i + 4] != 0x0A || method.Module.ResolveMethod(raw) is not ConstructorInfo target ||
                (target.DeclaringType != typeof(DateOnly) && target.DeclaringType != typeof(TimeOnly))) continue;
            if (!target.IsPublic || target.GetMethodBody() == null) throw new Exception(target.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(raw));
            string member = target.DeclaringType.FullName + "::" + target.Name;
            Console.Error.WriteLine($"{entry}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{member}\t{signature}\t{il[i]:X2}");
            i += 4;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(DateConstruction).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method.Name, method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateConstruction\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
