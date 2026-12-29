public static class Ledger
{
    private static readonly long initial;
    private static long balance;
    private static ulong sequence;
    private static float rate;
    private static double total;

    static Ledger()
    {
        initial = 0x123456789abcdefL;
        balance = initial;
    }

    public static int Set(int high, int low)
    {
        balance = ((long)high << 32) | (uint)low;
        sequence = ~(ulong)balance;
        rate = (float)high / low;
        total = high + low * 0.125;
        return (int)(balance ^ (balance >> 32));
    }

    // A failing division still leaves all four preceding managed writes visible.
    public static int Apply(int delta, int divisor)
    {
        balance += ((long)delta << 28) + delta;
        sequence = sequence * 0x9e3779b97f4a7c15UL + (uint)delta;
        rate += delta * 0.5f;
        total += delta * 0.125;
        return (int)(balance / divisor);
    }

    public static int Read(int part, int unused)
    {
        switch (part)
        {
            case 0: return (int)balance;
            case 1: return (int)(balance >> 32);
            case 2: return (int)sequence;
            case 3: return (int)(sequence >> 32);
            case 4: return (int)(rate * 1024);
            case 5: return (int)(total * 8);
            case 6: return (int)(total / 8);
            case 7: return rate == 0 ? (1f / rate < 0 ? -1 : 1) : rate > 0 ? 2 : rate < 0 ? -2 : 0;
            case 8: return (int)(initial >> 32);
            default: return -1;
        }
    }

    private static int Touch(ref long item, int delta) => (int)(item += delta);
    public static int Address(int delta, int unused) => Touch(ref balance, delta);
}
