public partial struct Gauge
{
    public partial Gauge(int seed);
    public partial int Value { get; init; }
}

public partial struct Gauge
{
    public partial Gauge(int seed) : this() => Value = seed;
    public partial int Value
    {
        get => field;
        init => field = checked(value * 3 + 1);
    }
    public static implicit operator Gauge(int value) => new(value);
    public static implicit operator Gauge(byte value) => new(value + 1);
    public static implicit operator Gauge(sbyte value) => new(value - 2);
    public static implicit operator Gauge(short value) => new(value + 3);
    public static implicit operator Gauge(ushort value) => new(value - 4);
    public static implicit operator Gauge(char value) => new(value + 5);
    public static implicit operator int(Gauge g) => g.Value + 10;
    public static implicit operator long(Gauge g) => g.Value + 100L;
    public static implicit operator double(Gauge g) => g.Value - 0.5;
    public static implicit operator bool(Gauge g) => g.Value < 0;
    public static implicit operator uint(Gauge g) => (uint)g.Value;
    public static implicit operator sbyte(Gauge g) => unchecked((sbyte)g.Value);
    public static implicit operator ushort(Gauge g) => unchecked((ushort)g.Value);
    public static implicit operator short(Gauge g) => unchecked((short)(g.Value + 200));
    public static implicit operator byte(Gauge g) => unchecked((byte)g.Value);
    public static implicit operator char(Gauge g) => unchecked((char)(g.Value + 65));
}

public static class GaugeExtensions
{
    extension<T>(ref T value) where T : struct
    {
        public TResult Replace<TResult>(T next, TResult receipt)
        {
            value = next;
            return receipt;
        }
    }
}

public static partial class Language14
{
    public static int ConversionSources()
    {
        Gauge a = byte.MaxValue;
        Gauge b = sbyte.MinValue;
        Gauge c = short.MinValue;
        Gauge d = ushort.MaxValue;
        Gauge e = '\uffff';
        return a.Value + 2 * b.Value + 3 * c.Value + 4 * d.Value + 5 * e.Value;
    }

    public static int ConversionTargets()
    {
        Gauge g = 5;
        int i = g;
        long l = g;
        double d = g;
        bool b = g;
        uint u = g;
        return b ? -1 : i + (int)l + (int)d + (int)u;
    }

    public static int SignedConversions()
    {
        Gauge g = 10930;
        short s = g;
        sbyte b = g;
        return 100 * s + b;
    }

    public static int UnsignedConversions()
    {
        Gauge g = -5;
        ushort s = g;
        byte b = g;
        char c = g;
        return (s - c) * 1000 + b;
    }

    public static int ConversionExchange()
    {
        Gauge g = 5;
        long original = g.Replace<Gauge, long>(-2, g);
        byte changed = g.Replace<Gauge, byte>(3, g);
        char last = g.Replace<Gauge, char>(new Gauge { Value = -7 }, g);
        return 100000 * (int)original + 1000 * changed + 10 * last + g.Value;
    }

    public static int ConversionCopy()
    {
        Gauge g = -5;
        Gauge saved = g;
        bool negative = g.Replace<Gauge, bool>(g with { Value = 85 }, g);
        sbyte first = saved;
        byte second = g;
        return negative ? (first * 100 + second) * 10 + g.Value : -1;
    }

    public static int ConversionOverflow()
    {
        Gauge g = -5;
        try
        {
            g.Replace<Gauge, ushort>(int.MaxValue, g);
            return -1;
        }
        catch (System.OverflowException)
        {
            ushort receipt = g.Replace<Gauge, ushort>(8, g);
            return receipt + g.Value;
        }
    }
}
