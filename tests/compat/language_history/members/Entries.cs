public static partial class Language14
{
    private static int Encode(Meter m) => 10 * m.Level + m.Writes;

    public static int NewOrDefault()
    {
        Meter empty = default;
        return Encode(new Meter()) - Encode(empty);
    }

    public static int SeedPositive() => Encode(new Meter(5));
    public static int SeedNegative() => Encode(new Meter(-7));

    public static int PartialIndexer()
    {
        var m = new Meter(5);
        m[2] += 4;
        return m[1] * 10 + m.Writes;
    }

    public static int RefWrite()
    {
        var m = new Meter(-7);
        m.Offset = 9;
        m.Shift(-6);
        return 10 * m.Offset + m.Writes;
    }

    public static int ValueCopy()
    {
        var m = new Meter(5);
        int preview = m.Preview(4);
        return preview * 1000 + Encode(m);
    }

    public static int StaticFactory() => Encode(Meter.Start(-9));

    public static int ReadOnlyBorrow()
    {
        var m = new Meter(5);
        ref readonly int count = ref m.ReadCount;
        int before = count;
        m.Shift(1);
        return 100 * before + 10 * count + m.Level;
    }

    public static int ReadOnlyCopy()
    {
        var m = new Meter(-7);
        return m.Snapshot;
    }

    public static int GenericExchange()
    {
        var m = new Meter(5);
        var previous = m.Exchange(new Meter(-7));
        previous.Shift(1);
        return Encode(previous) * 1000 + Encode(m);
    }

    public static int RefProperty()
    {
        var m = new Meter(5);
        ref int slot = ref m.CountSlot;
        slot += 7;
        m.Shift(1);
        return Encode(m) + slot;
    }

    public static int RefReceiver()
    {
        var m = new Meter(5);
        ref Meter alias = ref m.Alias;
        alias.Level = -2;
        return Encode(m);
    }

    public static int ArrayElement()
    {
        var cells = new Meter[2];
        cells[1] = new Meter(1);
        cells[1].Shift(4);
        return Encode(cells[1]) - Encode(cells[0]);
    }

    public static int OverflowRecovery()
    {
        var m = Meter.Start(5);
        try { m.Level = int.MaxValue; }
        catch (System.OverflowException)
        {
            int before = Encode(m);
            m.Offset = -13;
            return 1000 * before + Encode(m);
        }
        return -1;
    }
}
