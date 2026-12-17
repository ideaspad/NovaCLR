using System;

public static class Probe
{
    public static int Clamp(int x, int top)
    {
        if (x < 0) return 0;
        if (x > top) return top;
        return x;
    }

    public static int ViaExtension(int x) => x.Capped;
    public static int ViaField(int x) => new Meter { Value = x }.Value;
    public static int ViaSpan(int[] a) => First(a);
    private static int First(ReadOnlySpan<int> a) => a[0];
}

public static class Limits
{
    extension(int x)
    {
        public int Capped => Probe.Clamp(x, 10);
    }
}

public sealed class Meter
{
    public int Value { get; set => field = Probe.Clamp(value, 10); }
}

public static class Program
{
    public static int Main()
    {
        Console.WriteLine(Probe.Clamp(-1, 10));
        Console.WriteLine(Probe.Clamp(4, 10));
        Console.WriteLine(Probe.Clamp(11, 10));
        Console.WriteLine(Probe.ViaExtension(12));
        Console.WriteLine(Probe.ViaField(-2));
        Console.WriteLine(Probe.ViaSpan(new int[] { 7, 8 }));
        return 0;
    }
}
