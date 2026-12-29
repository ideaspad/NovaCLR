using System;
using System.Reflection;

public static class DateTimeConstruction
{
    private const long Last = 3155378975999999999L;
    private static long Tick(int x) => x == 0 ? 0 : x == 1 ? Last : x == -1 ? 1 :
                                       x == int.MinValue ? 1L << 32 : 630874244967891234L;
    private static DateTimeKind Tag(int x) => x == 0 ? DateTimeKind.Unspecified :
                                              x < 0 ? DateTimeKind.Utc : DateTimeKind.Local;
    private static DateOnly Day(int x) => DateOnly.FromDayNumber(x == 0 ? 0 : x == 1 ? 3652058 : 730178);
    private static TimeOnly Clock(int x) => TimeOnly.FromTimeSpan(new TimeSpan(
        x == 0 ? 0L : x == 1 ? 863999999999L : x == -1 ? 1L : 452967891234L));
    private static DateTime Tagged(DateOnly day, TimeOnly clock, DateTimeKind kind) =>
        new DateTime(day, clock, kind);
    private static DateTime Compose(int x) => Tagged(Day(x), Clock(x), Tag(x));
    private static int Stamp(DateTime date) =>
        unchecked((int)date.Ticks) ^ (int)(date.Ticks >> 32) ^ ((int)date.Kind << 28);

    public static int SignedTicks(int x)
    {
        var value = new DateTime(Tick(x));
        return Stamp(value);
    }

    public static int TaggedTicks(int x)
    {
        var value = new DateTime(Tick(x), Tag(x));
        return Stamp(value);
    }

    public static int Split(int x)
    {
        var value = new DateTime(Day(x), Clock(x));
        return Stamp(value);
    }

    public static int SplitKind(int x) => Stamp(Compose(x));
    public static int TagProjection(int x) => (int)Compose(x).Kind;
    public static int SplitLow(int x) => unchecked((int)Compose(x).Ticks);
    public static int SplitHigh(int x) => (int)(Compose(x).Ticks >> 32);

    public static int FromComponents(int x)
    {
        var day = new DateOnly(x == 0 ? 1 : x == 1 ? 9999 : 2000, x == 0 ? 1 : x == 1 ? 12 : 2,
                               x == 0 ? 1 : x == 1 ? 31 : 29);
        var clock = new TimeOnly(x == 0 ? 0 : 23, 58, 59, 999, x == 1 ? 999 : 123);
        var date = new DateTime(day, clock, Tag(x));
        return Stamp(date);
    }

    public static int CalendarParts(int x)
    {
        var value = new DateTime(x == 0 ? 1 : x == 1 ? 9999 : x == -1 ? 2000 : 2024,
                                 x == 0 ? 1 : x == 1 ? 12 : 2, x == 0 ? 1 : x == 1 ? 31 : 29);
        return Stamp(value);
    }

    private static int CheckTicks(ArgumentOutOfRangeException error)
    {
        const string text = "Ticks must be between DateTime.MinValue.Ticks and DateTime.MaxValue.Ticks. (Parameter 'ticks')";
        return error.ParamName == "ticks" && error.ActualValue == null && error.Message == text ? -1 : 1;
    }

    public static int InvalidSigned(int x)
    {
        try
        {
            return new DateTime(x == 0 ? long.MinValue : x == 1 ? long.MaxValue : -1L).Year;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return CheckTicks(error);
        }
    }

    public static int InvalidTicks(int x)
    {
        try
        {
            return new DateTime(x > 0 ? Last + 1 : -1L, (DateTimeKind)3).Year;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return CheckTicks(error);
        }
    }

    public static int InvalidKind(int x)
    {
        try
        {
            return new DateTime(Tick(x), (DateTimeKind)(x < 0 ? -1 : 3)).Year;
        }
        catch (ArgumentException error)
        {
            return error.ParamName == "kind" && error.Message == "Invalid DateTimeKind value. (Parameter 'kind')"
                ? -1 : 1;
        }
    }

    public static int InvalidCalendar(int x)
    {
        try
        {
            return new DateTime(x == 0 ? 0 : x == 1 ? 10000 : 1900,
                                x == int.MinValue ? -1 : 2, x == int.MaxValue ? 0 : 29).Day;
        }
        catch (ArgumentOutOfRangeException error)
        {
            const string text = "Year, Month, and Day parameters describe an un-representable DateTime.";
            return error.ParamName == null && error.ActualValue == null && error.Message == text ? -1 : 1;
        }
    }

    public static int Recover(int x)
    {
        var old = new DateTime(Tick(x), Tag(x));
        try
        {
            old = new DateTime(Day(x), Clock(x), (DateTimeKind)int.MaxValue);
            return -1;
        }
        catch (ArgumentException error)
        {
            return error.ParamName == "kind" ? Stamp(old) : -2;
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
                helper.DeclaringType == typeof(DateTimeConstruction))
            {
                Sites(entry, helper);
                i += 4;
                continue;
            }
            if (il[i + 4] != 0x0A || method.Module.ResolveMethod(raw) is not ConstructorInfo target ||
                target.DeclaringType != typeof(DateTime)) continue;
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
        foreach (var method in typeof(DateTimeConstruction).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method.Name, method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateTimeConstruction\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
