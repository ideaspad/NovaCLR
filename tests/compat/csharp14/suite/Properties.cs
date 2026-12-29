public sealed class Gauge
{
    public int Level
    {
        get;
        set => field = value < 0 ? 0 : value * 2;
    }
}

public static partial class Language14
{
    public static int FieldProperty()
    {
        var gauge = new Gauge { Level = 6 };
        int before = gauge.Level;
        gauge.Level = -1;
        return before * 10 + gauge.Level;
    }
}
