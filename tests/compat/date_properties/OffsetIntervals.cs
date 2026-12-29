using System;
using System.Reflection;

public static class OffsetIntervals
{
    private static DateTimeOffset Left(int x)
    {
        if (x == 0 || x == -1) return default;
        if (x == 1) return DateTimeOffset.MaxValue;
        if (x == int.MinValue) return new DateTimeOffset(630873804345678901L, new TimeSpan(504000000000L));
        return new DateTimeOffset(621355769999999999L, new TimeSpan(-198000000000L));
    }

    private static DateTimeOffset Right(int x)
    {
        if (x == 0 || x == 1) return DateTimeOffset.MinValue;
        if (x == -1) return DateTimeOffset.MaxValue;
        // The same instant as Left with the opposite fourteen-hour offset.
        if (x == int.MinValue) return new DateTimeOffset(630872796345678901L, new TimeSpan(-504000000000L));
        // Earlier local time and later instant.
        return new DateTimeOffset(621355762800000000L, new TimeSpan(-216000000000L));
    }

    public static int SubtractLow(int x) => unchecked((int)Left(x).Subtract(Right(x)).Ticks);
    public static int SubtractHigh(int x) => (int)(Left(x).Subtract(Right(x)).Ticks >> 32);
    public static int MinusLow(int x) => unchecked((int)(Left(x) - Right(x)).Ticks);
    public static int MinusHigh(int x) => (int)((Left(x) - Right(x)).Ticks >> 32);
    public static int Compare(int x) => DateTimeOffset.Compare(Left(x), Right(x));
    public static int CompareTo(int x) => Left(x).CompareTo(Right(x));
    public static int Equal(int x) => Left(x) == Right(x) ? 1 : 0;
    public static int NotEqual(int x) => Left(x) != Right(x) ? 1 : 0;
    public static int Less(int x) => Left(x) < Right(x) ? 1 : 0;
    public static int LessEqual(int x) => Left(x) <= Right(x) ? 1 : 0;
    public static int Greater(int x) => Left(x) > Right(x) ? 1 : 0;
    public static int GreaterEqual(int x) => Left(x) >= Right(x) ? 1 : 0;
    public static int Same(int x) => Left(x).Equals(Right(x)) ? 1 : 0;
    public static int SameInstant(int x) => DateTimeOffset.Equals(Left(x), Right(x)) ? 1 : 0;
    public static int Exact(int x) => Left(x).EqualsExact(Right(x)) ? 1 : 0;
    public static int Hash(int x) => Left(x).GetHashCode();
    public static int Boxed(int x) => Left(x).Equals((object)Right(x)) ? 1 : 0;
    public static int Null(int x) => Left(x).Equals((object)null) ? 1 : 0;
    public static int Other(int x) => Left(x).Equals((object)new DateTime(0L)) ? 1 : 0;

    private static void Sites(MethodInfo method)
    {
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] is not (0x28 or 0x6f) || il[i + 4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            if (method.Module.ResolveMethod(token) is not MethodInfo target) continue;
            if (target.DeclaringType == typeof(object))
            {
                if (i < 6 || il[i - 6] != 0xfe || il[i - 5] != 0x16 ||
                    method.Module.ResolveType(BitConverter.ToInt32(il, i - 4)) != typeof(DateTimeOffset))
                    throw new Exception("unconstrained Object call");
                target = typeof(DateTimeOffset).GetMethod(target.Name,
                    target.Name == nameof(object.Equals) ? [typeof(object)] : Type.EmptyTypes);
            }
            if (target.DeclaringType != typeof(DateTimeOffset)) continue;
            if (target.GetMethodBody() == null) throw new Exception(target.Name);
            string signature = Convert.ToHexString(method.Module.ResolveSignature(token));
            Console.Error.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\tSystem.DateTimeOffset::{target.Name}\t{signature}");
            i += 4;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in typeof(OffsetIntervals).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == nameof(Main)) continue;
            Sites(method);
            var call = method.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"OffsetIntervals\t{method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, call)));
        }
    }
}
