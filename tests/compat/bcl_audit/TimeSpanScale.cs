using System;

public static class Entry
{
    private static int Fold(long ticks) => unchecked((int)ticks * 31 + (int)(ticks >> 32));

    public static int Right(int x) => Fold((TimeSpan.FromTicks(2L * x + 1) * 0.5).Ticks);
    public static int Left(int x) => Fold((-0.5 * TimeSpan.FromTicks(2L * x + 1)).Ticks);
    public static int Divide(int x) => Fold((TimeSpan.FromTicks(2L * x + 1) / 2.0).Ticks);
    public static int Multiply(int x) => Fold(TimeSpan.FromTicks(2L * x + 1).Multiply(1.5).Ticks);
    public static int Split(int x) => Fold(TimeSpan.FromTicks(2L * x + 1).Divide(-2.0).Ticks);
    public static int HalfStep(int x) =>
        Fold(TimeSpan.FromTicks(1).Multiply(0.5 + x * 1.1102230246251565e-16).Ticks);

    public static int Large(int x)
    {
        long ticks = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : (1L << 52) * x + x;
        return Fold((TimeSpan.FromTicks(ticks) * 1.0).Ticks);
    }

    public static int Ratio(int x)
    {
        double value = TimeSpan.FromTicks(x).Divide(TimeSpan.FromTicks(0));
        return value < 0 ? -1 : value > 0 ? 1 : 0;
    }

    public static int Fraction(int x) =>
        (int)(TimeSpan.FromTicks(2L * x + 1).Divide(TimeSpan.FromTicks(-7)) * 3);

    public static int InfiniteDivisor(int x) =>
        Fold(TimeSpan.FromTicks(x).Divide(double.NegativeInfinity).Ticks);

    public static int InvalidFactor(int x)
    {
        try { return Fold(TimeSpan.FromTicks(x).Multiply(double.NaN).Ticks); }
        catch (ArgumentException e) { return e.ParamName == "factor" ? 19 : -19; }
    }

    public static int InvalidDivisor(int x)
    {
        try { return Fold((TimeSpan.FromTicks(x) / double.NaN).Ticks); }
        catch (ArgumentException e) { return e.ParamName == "divisor" ? 23 : -23; }
    }

    public static int ZeroDivisor(int x)
    {
        var value = TimeSpan.FromTicks(x);
        try { return Fold((value / 0.0).Ticks); }
        catch (OverflowException) { return Fold(value.Divide(2.0).Ticks) ^ 71; }
    }

    public static int Outside(int x)
    {
        long ticks = x < 0 ? long.MinValue : long.MaxValue;
        try { return Fold((1.0000000000000002 * TimeSpan.FromTicks(ticks)).Ticks); }
        catch (OverflowException) { return 31; }
    }

    public static int TinyDivisor(int x)
    {
        try { return Fold(TimeSpan.FromTicks(x).Divide(double.Epsilon).Ticks); }
        catch (OverflowException) { return 47; }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Right, Left, Divide, Multiply, Split, HalfStep, Large, Ratio,
            Fraction, InfiniteDivisor, InvalidFactor, InvalidDivisor, ZeroDivisor, Outside, TinyDivisor];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
