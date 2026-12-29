using System;
using System.Reflection;

public static class DateConversion
{
    private static DateTime Sample(int x)
    {
        if (x == 0) return new DateTime(0L, DateTimeKind.Unspecified);
        if (x == 1) return new DateTime(3155378975999999999L, DateTimeKind.Local);
        if (x == -1) return new DateTime(630874244967891234L, DateTimeKind.Utc);
        if (x == int.MinValue) return new DateTime(599317055999999999L, DateTimeKind.Unspecified);
        return new DateTime(863999999999L, DateTimeKind.Utc);
    }

    private static DateOnly Day(int x)
    {
        if (x == 0) return new DateOnly(1, 1, 1);
        if (x == 1) return new DateOnly(9999, 12, 31);
        if (x == -1) return new DateOnly(2000, 2, 29);
        if (x == int.MinValue) return new DateOnly(1900, 2, 28);
        return new DateOnly(1, 1, 1);
    }

    private static TimeOnly Clock(int x)
    {
        if (x == 0) return new TimeOnly(0L);
        if (x == -1) return new TimeOnly(452967891234L);
        return new TimeOnly(863999999999L);
    }

    public static int ExtractDay(int x) => DateOnly.FromDateTime(Sample(x)) == Day(x) ? 1 : 0;
    public static int ExtractClock(int x) => TimeOnly.FromDateTime(Sample(x)) == Clock(x) ? 1 : 0;
    public static int Combine(int x) => Day(x).ToDateTime(Clock(x)) == Sample(x) ? 1 : 0;
    public static int BinaryLow(int x) => unchecked((int)Day(x).ToDateTime(Clock(x)).ToBinary());
    public static int BinaryHigh(int x) => (int)(Day(x).ToDateTime(Clock(x)).ToBinary() >> 32);

    public static int RoundTrip(int x)
    {
        var value = Sample(x);
        var date = DateOnly.FromDateTime(value);
        var clock = TimeOnly.FromDateTime(value);
        return date.ToDateTime(clock) == value ? 1 : 0;
    }

    public static int Reassign(int x)
    {
        var value = Sample(x);
        var date = DateOnly.FromDateTime(value);
        value = Sample(-1);
        var clock = TimeOnly.FromDateTime(value);
        DateTime combined = date.ToDateTime(clock);
        return DateOnly.FromDateTime(combined) == Day(x) && TimeOnly.FromDateTime(combined) == Clock(-1) ? 1 : 0;
    }

    public static int Recover(int x)
    {
        var value = Sample(x);
        try
        {
            return DateOnly.FromDateTime(value) == Day(x) ? 1 : 0;
        }
        catch (DivideByZeroException)
        {
            // A private fault control exercises recovery with the original argument.
            return TimeOnly.FromDateTime(value) == Clock(x) ? 2 : 0;
        }
    }

    public static int Sweep(int x)
    {
        int start = x == 0 ? 1 : x == 1 ? 2 : x == -1 ? 3 : x == int.MinValue ? 4 : 5;
        int count = 0;
        for (int year = start; year <= 9999; year += 5)
        {
            DateTime arg = new DateTime(year, 3, 1, 1, 2, 3);
            DateOnly date = DateOnly.FromDateTime(arg);
            TimeOnly clock = TimeOnly.FromDateTime(arg);
            if (date.ToDateTime(clock) != arg || date != new DateOnly(year, 3, 1) || clock != new TimeOnly(1, 2, 3))
                return -year;
            count++;
        }
        return count;
    }

    private static void Sites(MethodInfo entry)
    {
        byte[] il = entry.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            if (entry.Module.ResolveMethod(raw) is not MethodInfo target ||
                (target.DeclaringType != typeof(DateOnly) && target.DeclaringType != typeof(TimeOnly)) ||
                (target.Name != "FromDateTime" && target.Name != "ToDateTime")) continue;
            if (target.GetParameters().Length != 1 || target.GetMethodBody() == null) throw new Exception(entry.Name);
            if (entry.Name == nameof(Recover) && target.DeclaringType == typeof(TimeOnly)) continue;
            string signature = Convert.ToHexString(entry.Module.ResolveSignature(raw));
            Console.Error.WriteLine($"{entry.Name}\t{entry.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t{signature}");
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(DateConversion).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            if (method.Name != nameof(Sweep)) Sites(method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"DateConversion\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
