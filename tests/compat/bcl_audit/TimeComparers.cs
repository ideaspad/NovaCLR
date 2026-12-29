using System;
using System.Collections.Generic;

public static class Entry
{
    private static DateTime Date(int x) => new(638712864000000000L + x, DateTimeKind.Utc);
    private static DateTime DateOther(int x) => new(638712864000000000L + (x == 0 ? 0 : x / 2), DateTimeKind.Local);
    private static TimeSpan Span(int x) => new(x == int.MinValue ? long.MinValue : x == int.MaxValue ?
        long.MaxValue : 0x100000001L * x);

    public static int DateCompare(int x) => DateTime.Compare(Date(x), DateOther(x));
    public static int DateCompareTo(int x) => Date(x).CompareTo(DateOther(x));
    public static int DateEquals(int x) => EqualityComparer<DateTime>.Default.Equals(Date(x), DateOther(x)) ? 1 : 0;
    public static int SpanEquals(int x) => EqualityComparer<TimeSpan>.Default.Equals(Span(x), Span(0)) ? 1 : 0;
    public static int DateHash(int x) => EqualityComparer<DateTime>.Default.GetHashCode(Date(x));
    public static int SpanHash(int x) => EqualityComparer<TimeSpan>.Default.GetHashCode(Span(x));
    public static int DateOrder(int x) => Comparer<DateTime>.Default.Compare(Date(x), DateOther(x));
    public static int SpanOrder(int x) => Comparer<TimeSpan>.Default.Compare(Span(x), Span(0));
    public static int Repeated(int x) =>
        ReferenceEquals(Comparer<TimeSpan>.Default, Comparer<TimeSpan>.Default) &&
        ReferenceEquals(EqualityComparer<DateTime>.Default, EqualityComparer<DateTime>.Default) ? x : ~x;
    public static int Distinct(int x) =>
        x ^ (ReferenceEquals(Comparer<DateTime>.Default, EqualityComparer<int>.Default) ? 1 : 0) ^
            (ReferenceEquals(Comparer<DateTime>.Default, Comparer<TimeSpan>.Default) ? 2 : 0) ^
            (ReferenceEquals(EqualityComparer<DateTime>.Default, EqualityComparer<TimeSpan>.Default) ? 4 : 0) ^
            (ReferenceEquals(Comparer<DateTime>.Default, EqualityComparer<DateTime>.Default) ? 8 : 0);
    public static int Both(int x) =>
        Comparer<DateTime>.Default.Compare(Date(x), DateOther(x)) * 7 +
        Comparer<TimeSpan>.Default.Compare(Span(0), Span(x)) * 3 +
        (EqualityComparer<TimeSpan>.Default.Equals(Span(x), Span(0)) ? 2 : 0) +
        (EqualityComparer<DateTime>.Default.Equals(Date(x), DateOther(x)) ? 1 : 0);
    public static int Retained(int x)
    {
        var eq = EqualityComparer<TimeSpan>.Default;
        var order = Comparer<DateTime>.Default;
        GC.Collect();
        return eq.GetHashCode(Span(x)) ^ order.Compare(Date(x), DateOther(x)) ^
            (ReferenceEquals(eq, EqualityComparer<TimeSpan>.Default) ? 64 : 0) ^
            (ReferenceEquals(order, Comparer<DateTime>.Default) ? 32 : 0);
    }

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] {
            DateCompare, DateCompareTo, DateEquals, SpanEquals, DateHash, SpanHash,
            DateOrder, SpanOrder, Repeated, Distinct, Both, Retained })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
