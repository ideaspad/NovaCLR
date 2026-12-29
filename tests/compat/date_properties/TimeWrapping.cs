using System;
using System.Reflection;

public static class TimeWrapping
{
    private const long Last = 863999999999L;

    private static TimeOnly Clock(int x) =>
        new TimeOnly(x == 0 || x == -1 ? 0 : x == 1 ? Last : 452967891234L);

    private static TimeSpan Delta(int x) =>
        new TimeSpan(x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x);

    private static double Hours(int x) =>
        x == int.MinValue ? -49.875 : x == int.MaxValue ? 49.875 : x * 0.125;

    private static double Minutes(int x) =>
        x == int.MinValue ? -1441.25 : x == int.MaxValue ? 1441.25 : x * 1440.0;

    private static TimeOnly Shift(int x, out int days) => Clock(x).Add(Delta(x), out days);
    private static TimeOnly ByHour(int x, out int days) => Clock(x).AddHours(Hours(x), out days);
    private static TimeOnly ByMinute(int x, out int days) => Clock(x).AddMinutes(Minutes(x), out days);

    public static int DeltaDays(int x)
    {
        Shift(x, out int days);
        return days;
    }

    public static int DeltaLow(int x) => unchecked((int)Shift(x, out _).Ticks);
    public static int DeltaHigh(int x) => (int)(Shift(x, out _).Ticks >> 32);

    public static int HourDays(int x)
    {
        ByHour(x, out int days);
        return days;
    }

    public static int HourLow(int x) => unchecked((int)ByHour(x, out _).Ticks);
    public static int HourHigh(int x) => (int)(ByHour(x, out _).Ticks >> 32);

    public static int MinuteDays(int x)
    {
        ByMinute(x, out int days);
        return days;
    }

    public static int MinuteLow(int x) => unchecked((int)ByMinute(x, out _).Ticks);
    public static int MinuteHigh(int x) => (int)(ByMinute(x, out _).Ticks >> 32);

    public static int Reuse(int x)
    {
        var value = Clock(x).Add(Delta(x), out int days);
        int first = days;
        value = value.AddMinutes(Minutes(x), out days);
        return unchecked(first * 31 + days + (int)value.Ticks);
    }

    public static int ArrayDestination(int x)
    {
        var days = new int[2];
        days[0] = 101;
        days[1] = 202;
        Clock(x).AddHours(Hours(x), out days[1]);
        return days[0] * 100 + days[1];
    }

    public static int AliasArgument(int x)
    {
        var value = Clock(x).Add(Delta(x), out x);
        return unchecked((int)value.Ticks ^ x);
    }

    private static void Sites(string entry, MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (il[i + 4] == 6 && method.Module.ResolveMethod(raw) is MethodInfo helper &&
                helper.DeclaringType == typeof(TimeWrapping))
            {
                Sites(entry, helper);
                i += 4;
                continue;
            }
            if (il[i + 4] != 0x0A || method.Module.ResolveMethod(raw) is not MethodInfo target ||
                target.DeclaringType != typeof(TimeOnly) ||
                !target.Name.StartsWith("Add", StringComparison.Ordinal)) continue;
            var parameters = target.GetParameters();
            if (target.IsStatic || target.GetMethodBody() == null || parameters.Length != 2 || !parameters[1].IsOut ||
                parameters[1].ParameterType != typeof(int).MakeByRefType()) throw new Exception(target.Name);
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
        foreach (var method in typeof(TimeWrapping).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method.Name, method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"TimeWrapping\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
