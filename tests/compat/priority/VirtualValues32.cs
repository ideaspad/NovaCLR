using System;
using System.Globalization;

public static class VirtualValues32Cases
{
    private static bool Same<T>(T left, T right) where T : IEquatable<T> => left.Equals(right);
    private static int Order<T>(T left, T right) where T : IComparable<T> => left.CompareTo(right);
    private static string Describe<T>(T value) where T : struct => value.ToString();
    private static int Hash<T>(T value) where T : struct => value.GetHashCode();
    private static string Format<T>(T value, string spec) where T : struct, IFormattable =>
        value.ToString(spec, CultureInfo.InvariantCulture);
    private static string DefaultFormat<T>(T value) where T : IFormattable =>
        value.ToString(null, null);

    private static class Compare<T> where T : IEquatable<T>, IComparable<T>
    {
        public static int Choose(T left, T right) => left.Equals(right) ? 22 : right.CompareTo(left);
        public static int CompareBoth<U>(T left, T right, U first, U second) where U : IComparable<U> =>
            left.CompareTo(right) + 17 * first.CompareTo(second);
    }
    private static int Forward<T>(T value, T other) where T : IEquatable<T>, IComparable<T> =>
        Same(value, other) ? 17 : Order(value, other);

    private static int Different<T, U>(T x, U y, T other, U another)
        where T : IComparable<T> where U : IEquatable<U> =>
        (y.Equals(another) ? 31 : 0) + x.CompareTo(other);

    public static int IntSame(int x) => Same(x, 1) ? 1 : 0;
    public static int IntOrder(int x) => Order(x, 0);
    public static int IntText(int x) => Describe(x).Length;
    public static int TypeSlot(int x) => Compare<int>.Choose(x, -1) + Compare<double>.Choose(x, 1.0) * 11;
    public static int BothScopes(int x) => Compare<long>.CompareBoth(x, 0L, 1.0f, (float)x)
        + 31 * Compare<double>.CompareBoth(x, double.NaN, x, 1);
    public static int NullFormat(int x) => DefaultFormat(x).Length + DefaultFormat((long)x).Length;
    public static int FloatSame(int x) => Same(float.NaN, x == 0 ? float.NaN : (float)x) ? 1 : 0;
    public static int LongOrder(int x) => Order((long)x, -1L);
    public static int DoubleOrder(int x) => Order(x == 0 ? double.NaN : (double)x, double.NaN);
    public static int ClosedForward(int x) => Forward(x, -1) + Forward((double)x, 1.0) * 31
        + Forward((long)x, 0L) * 311 + Forward((float)x, -1f) * 3111;
    public static int DistinctSlots(int x) => Different(x, (double)x, -2, 1.0)
        + 13 * Different((long)x, (float)x, -1L, 0f);
    public static int ValueHash(int x) => Hash(x) ^ Hash((long)x) ^ Hash((float)x) ^ Hash((double)x);
    public static int ValueText(int x) => Describe((float)(x & 3)).Length + Describe((long)x).Length
        + Describe((double)(x & 15)).Length;
    public static int ValueFormat(int x) => Format(x, "X8")[0] + Format((long)x, "D7").Length
        + Format((float)(x & 3), "F3")[2] + Format((double)(x & 7), "F1").Length;

    private static int OrderBox<T>(T x, object y) where T : struct, IComparable => x.CompareTo(y);
    private static bool EqualBox<T>(T x, object y) where T : struct => x.Equals(y);
    private static int TypeCodeOf<T>(T x) where T : struct, IConvertible => (int)x.GetTypeCode();

    public static int BoxedOrder(int x) => OrderBox(x, 1) + 7 * OrderBox((long)x, 0L)
        + 17 * OrderBox((float)x, -1f) + 57 * OrderBox((double)x, double.NaN);
    public static int NullOrder(int x) => OrderBox(x, null) + OrderBox((double)x, null);
    public static int BoxedValue(int x) => (EqualBox(x, x) ? 1 : 0) + (EqualBox((long)x, x) ? 2 : 0)
        + (EqualBox(float.NaN, -float.NaN) ? 4 : 0) + (EqualBox((double)x, null) ? 8 : 0);
    public static int Codes(int x) => TypeCodeOf(x) + 37 * TypeCodeOf((long)x)
        + 319 * TypeCodeOf((float)x) + 3121 * TypeCodeOf((double)x);
    public static int WrongBox(int x)
    {
        try { return OrderBox(x, (long)x); }
        catch (ArgumentException) { return 19; }
    }
}
