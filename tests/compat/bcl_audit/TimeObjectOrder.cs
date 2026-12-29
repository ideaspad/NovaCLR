using System;

public static class Entry
{
    private static TimeSpan Span(int x) => new(x == int.MinValue ? long.MinValue :
        x == int.MaxValue ? long.MaxValue : (long)x * 4294967297L);

    private static DateTime Date(int x) => new(638712864000000000L + x, DateTimeKind.Utc);
    private static DateTime Local(int x) => new(638712864000000000L + x, DateTimeKind.Local);

    public static int SpanBox(int x) => Span(x).CompareTo((object)Span(0));
    public static int SpanNull(int x) => Span(x).CompareTo(null);
    public static int DateBox(int x) => Date(x).CompareTo((object)Local(0));
    public static int DateNull(int x) => Date(x).CompareTo(null);
    public static int EqualTicks(int x) => Local(x).CompareTo((object)Date(x));

    public static int Retained(int x)
    {
        object value = Span(x);
        GC.Collect();
        return Span(0).CompareTo(value);
    }

    public static int SpanForeign(int x)
    {
        var left = Span(x);
        try { return left.CompareTo((object)Date(x)); }
        catch (ArgumentException e)
        {
            return e.ParamName == null ? 41 + left.CompareTo((object)Span(0)) : -41;
        }
    }

    public static int DateForeign(int x)
    {
        var left = Date(x);
        try { return left.CompareTo((object)Span(x)); }
        catch (ArgumentException e)
        {
            return e.ParamName == null ? 47 + left.CompareTo((object)Local(0)) : -47;
        }
    }

    public static int SpanInteger(int x)
    {
        try { return Span(x).CompareTo((object)x); }
        catch (ArgumentException e) { return e.HResult ^ e.Message.Length; }
    }

    public static int DateText(int x)
    {
        try { return Date(x).CompareTo("unrelated"); }
        catch (ArgumentException e) { return e.HResult ^ e.Message.Length; }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [SpanBox, SpanNull, DateBox, DateNull, EqualTicks,
            Retained, SpanForeign, DateForeign, SpanInteger, DateText];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
