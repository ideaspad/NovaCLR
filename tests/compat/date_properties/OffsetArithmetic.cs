using System;
using System.Reflection;

public static class OffsetArithmetic
{
    private const long Limit = 3155378975999999999L;
    private const long FourteenHours = 504000000000L;

    private static DateTimeOffset Start(int x)
    {
        if (x == 0) return new DateTimeOffset(1L, new TimeSpan(0L));
        if (x == 1) return new DateTimeOffset(Limit - 1, new TimeSpan(0L));
        if (x == -1) return new DateTimeOffset(630873804345678901L, new TimeSpan(FourteenHours));
        if (x == int.MinValue) return new DateTimeOffset(599317055999999999L, new TimeSpan(-FourteenHours));
        return new DateTimeOffset(621355769999999999L, new TimeSpan(-198000000000L));
    }

    private static long Step(int x) =>
        x == 0 || x == 1 ? 1L : x == -1 ? 864000000001L : x == int.MinValue ? -864000000011L : -10001L;

    private static DateTimeOffset Edge(int x)
    {
        if (x == 0) return DateTimeOffset.MaxValue;
        if (x == 1) return DateTimeOffset.MinValue;
        if (x == -1) return new DateTimeOffset(Limit - FourteenHours, new TimeSpan(-FourteenHours));
        if (x == int.MinValue) return new DateTimeOffset(FourteenHours, new TimeSpan(FourteenHours));
        return DateTimeOffset.UnixEpoch;
    }

    private static long Outward(int x) => x == 0 || x == -1 ? 1L : x == int.MaxValue ? long.MaxValue : -1L;

    private static DateTimeOffset AddAt(int x) => Start(x).Add(new TimeSpan(Step(x)));
    private static DateTimeOffset SubtractAt(int x) => Start(x).Subtract(new TimeSpan(Step(x)));
    private static DateTimeOffset PlusAt(int x) => Start(x) + new TimeSpan(Step(x));
    private static DateTimeOffset MinusAt(int x) => Start(x) - new TimeSpan(Step(x));
    private static DateTimeOffset AddTicksAt(int x) => Start(x).AddTicks(Step(x));

    public static int AddWallLow(int x) => unchecked((int)AddAt(x).Ticks);
    public static int AddWallHigh(int x) => (int)(AddAt(x).Ticks >> 32);
    public static int AddUtcLow(int x) => unchecked((int)AddAt(x).UtcTicks);
    public static int AddUtcHigh(int x) => (int)(AddAt(x).UtcTicks >> 32);
    public static int AddOffset(int x) => AddAt(x).TotalOffsetMinutes;

    public static int SubtractWallLow(int x) => unchecked((int)SubtractAt(x).Ticks);
    public static int SubtractWallHigh(int x) => (int)(SubtractAt(x).Ticks >> 32);
    public static int SubtractUtcLow(int x) => unchecked((int)SubtractAt(x).UtcTicks);
    public static int SubtractUtcHigh(int x) => (int)(SubtractAt(x).UtcTicks >> 32);
    public static int SubtractOffset(int x) => SubtractAt(x).TotalOffsetMinutes;

    public static int PlusWallLow(int x) => unchecked((int)PlusAt(x).Ticks);
    public static int PlusWallHigh(int x) => (int)(PlusAt(x).Ticks >> 32);
    public static int PlusUtcLow(int x) => unchecked((int)PlusAt(x).UtcTicks);
    public static int PlusUtcHigh(int x) => (int)(PlusAt(x).UtcTicks >> 32);
    public static int PlusOffset(int x) => PlusAt(x).TotalOffsetMinutes;

    public static int MinusWallLow(int x) => unchecked((int)MinusAt(x).Ticks);
    public static int MinusWallHigh(int x) => (int)(MinusAt(x).Ticks >> 32);
    public static int MinusUtcLow(int x) => unchecked((int)MinusAt(x).UtcTicks);
    public static int MinusUtcHigh(int x) => (int)(MinusAt(x).UtcTicks >> 32);
    public static int MinusOffset(int x) => MinusAt(x).TotalOffsetMinutes;

    public static int AddTicksWallLow(int x) => unchecked((int)AddTicksAt(x).Ticks);
    public static int AddTicksWallHigh(int x) => (int)(AddTicksAt(x).Ticks >> 32);
    public static int AddTicksUtcLow(int x) => unchecked((int)AddTicksAt(x).UtcTicks);
    public static int AddTicksUtcHigh(int x) => (int)(AddTicksAt(x).UtcTicks >> 32);
    public static int AddTicksOffset(int x) => AddTicksAt(x).TotalOffsetMinutes;

    public static int AddError(int x)
    {
        var value = Edge(x);
        long before = value.UtcTicks;
        long amount = Outward(x);
        try
        {
            value = value.Add(new TimeSpan(amount));
            return 0;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (value.UtcTicks != before || error.ActualValue != null) return -1;
            return error.ParamName == "offset" ? 3 : error.ParamName == "value" ? 1 : error.ParamName == "t" ? 2 : -2;
        }
    }

    public static int SubtractError(int x)
    {
        var value = Edge(x);
        long before = value.UtcTicks;
        long amount = x == int.MaxValue ? long.MinValue : -Outward(x);
        try
        {
            value = value.Subtract(new TimeSpan(amount));
            return 0;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (value.UtcTicks != before || error.ActualValue != null) return -1;
            return error.ParamName == "offset" ? 3 : error.ParamName == "value" ? 1 : error.ParamName == "t" ? 2 : -2;
        }
    }

    public static int PlusError(int x)
    {
        var value = Edge(x);
        long before = value.UtcTicks;
        long amount = Outward(x);
        try
        {
            value = value + new TimeSpan(amount);
            return 0;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (value.UtcTicks != before || error.ActualValue != null) return -1;
            return error.ParamName == "offset" ? 3 : error.ParamName == "value" ? 1 : error.ParamName == "t" ? 2 : -2;
        }
    }

    public static int MinusError(int x)
    {
        var value = Edge(x);
        long before = value.UtcTicks;
        long amount = x == int.MaxValue ? long.MinValue : -Outward(x);
        try
        {
            value = value - new TimeSpan(amount);
            return 0;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (value.UtcTicks != before || error.ActualValue != null) return -1;
            return error.ParamName == "offset" ? 3 : error.ParamName == "value" ? 1 : error.ParamName == "t" ? 2 : -2;
        }
    }

    public static int AddTicksError(int x)
    {
        var value = Edge(x);
        long before = value.UtcTicks;
        long amount = Outward(x);
        try
        {
            value = value.AddTicks(amount);
            return 0;
        }
        catch (ArgumentOutOfRangeException error)
        {
            if (value.UtcTicks != before || error.ActualValue != null) return -1;
            return error.ParamName == "offset" ? 3 : error.ParamName == "value" ? 1 : error.ParamName == "t" ? 2 : -2;
        }
    }

    private static void Sites(string entry, MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || (il[i + 4] != 0x0A && il[i + 4] != 6)) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            if (method.Module.ResolveMethod(token) is not MethodInfo target) continue;
            if (target.DeclaringType == typeof(OffsetArithmetic) && target.Name.EndsWith("At", StringComparison.Ordinal))
            {
                Sites(entry, target);
                continue;
            }
            if (target.DeclaringType != typeof(DateTimeOffset) || target.ReturnType != typeof(DateTimeOffset))
                continue;
            if (target.GetMethodBody() == null) throw new Exception(target.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(token));
            Console.Error.WriteLine($"{entry}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\tSystem.DateTimeOffset::{target.Name}\t{signature}");
            i += 4;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(OffsetArithmetic).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method.Name, method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"OffsetArithmetic\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
