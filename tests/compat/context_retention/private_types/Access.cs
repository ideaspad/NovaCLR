#if RELAY
public static class Relay
{
    public static int Read(int n) => n ^ Middle.Value;
}
#else
public static class Access
{
    public static int Read(int n) => n ^ Regular.Number;
    public static int Int(int n) => n ^ Cell<int>.Value;
    public static int Long(int n) => n ^ Cell<long>.Value;
    public static int Unsigned(int n) => n ^ Cell<uint>.Value;
    public static int Text(int n) => n ^ Cell<string>.Value;
    public static int Edit(int n) => n ^ ++Regular.Number;
    public static int Direct(int n) => n ^ Broken.Value;
    public static int Nested(int n) => n ^ Wrapped<int>.Value;
    public static int Sibling(int n) => n ^ Wrapped<long>.Value;
    public static int Set(int n) => Ledger.Divisor = n;
    public static int Collect(int n) => n ^ Collecting.Value;
}

public static class Middle
{
    public static readonly int Value;

    static Middle()
    {
        Value = Wrapped<int>.Value;
    }
}
#endif
