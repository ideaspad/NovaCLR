using System;
using System.Reflection;

public static class DateFactories
{
    private static int Index(int x) => x == int.MinValue ? 0 : x == int.MaxValue ? 3652058 : 730178 + x;

    public static int DayNumber(int x) => DateOnly.FromDayNumber(Index(x)).DayNumber;

    public static int DayOrder(int x)
    {
        var date = DateOnly.FromDayNumber(Index(x));
        var other = date.AddDays(x == int.MaxValue ? -1 : 1);
        return date < other ? 1 : -1;
    }

    private static long Clock(int x)
    {
        long ticks = x == 0 ? 0L : x == 1 ? 1L : x == -1 ? 863999999999L :
                     x == int.MinValue ? 4294967296L : 432001234567L;
        return TimeOnly.FromTimeSpan(new TimeSpan(ticks)).Ticks;
    }

    public static int ClockLow(int x) => unchecked((int)Clock(x));
    public static int ClockHigh(int x) => (int)(Clock(x) >> 32);

    public static int InvalidDay(int x)
    {
        int value = x == 0 ? -2 : x == 1 ? 3652059 : x;
        try
        {
            return DateOnly.FromDayNumber(value).DayNumber;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (error.ParamName != "dayNumber" || error.ActualValue == null || (int)error.ActualValue != value)
                return 1;
            if (x == -1 && error.Message != "Day number must be between 0 and DateOnly.MaxValue.DayNumber. " +
                                           "(Parameter 'dayNumber')\r\nActual value was -1.") return 2;
            return -error.Message.Length;
        }
    }

    public static int InvalidClock(int x)
    {
        long ticks = x == 0 ? 864000000000L : x == 1 ? 864000000001L : x == -1 ? -1L :
                     x == int.MinValue ? long.MinValue : long.MaxValue;
        try
        {
            return TimeOnly.FromTimeSpan(new TimeSpan(ticks)).Hour;
        }
        catch (ArgumentOutOfRangeException error)
        {
            // The doubled word is present in the reference resource.
            return error.ParamName == "ticks" && error.ActualValue == null &&
                   error.Message == "Ticks must be between 0 and and TimeOnly.MaxValue.Ticks. (Parameter 'ticks')"
                ? -1 : 1;
        }
    }

    private static void Site(string entry, MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (method.Module.ResolveMethod(raw) is not MethodInfo target ||
                (target.Name != "FromDayNumber" && target.Name != "FromTimeSpan")) continue;
            if (!target.IsStatic || target.GetMethodBody() == null) throw new Exception(target.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(raw));
            string member = target.DeclaringType.FullName + "::" + target.Name;
            Console.Error.WriteLine($"{entry}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{member}\t{signature}");
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        var clock = typeof(DateFactories).GetMethod(nameof(Clock), BindingFlags.NonPublic | BindingFlags.Static);
        foreach (var method in typeof(DateFactories).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Site(method.Name, method.Name is nameof(ClockLow) or nameof(ClockHigh) ? clock : method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateFactories\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
