public sealed partial class Meter
{
    public partial int Value { get; set; }
}

public sealed partial class Meter
{
    private int total;
    public partial int Value
    {
        get => total;
        set => total += value;
    }
}

public static partial class Language14
{
    private static int Accumulate(int delta)
    {
        Meter meter = new Meter { Value = 4 };
        meter.Value = delta;
        return meter.Value;
    }

    public static int Positive130() => Accumulate(11);
    public static int Negative130() => Accumulate(-13);
}
