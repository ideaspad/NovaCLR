using System.Runtime.InteropServices;

[StructLayout(LayoutKind.Sequential, Pack = 1)]
public struct Sample
{
    public int Tag;
    public long Ticks;
    public float Weight;
    public double Total;
    public ulong Mask;
    public int Fence;

    public Sample(int x, int y)
    {
        Tag = x ^ 0x224466;
        Ticks = ((long)x << 32) | (uint)y;
        Weight = x * 0.5f + 0.25f;
        Total = y + x * 0.125;
        Mask = ~(ulong)Ticks;
        Fence = y ^ 0x13579b;
    }

    public void Advance(int steps)
    {
        Ticks += (long)steps << 26;
        Mask ^= (ulong)(uint)steps << 35;
        Weight = Weight + 0.125f;
        Total = Total - steps * 0.25;
    }
}

[StructLayout(LayoutKind.Explicit, Pack = 1, Size = 36)]
public struct SampleView
{
    [FieldOffset(0)] public Sample Value;
    [FieldOffset(0)] public int First;
    [FieldOffset(4)] public int Low;
    [FieldOffset(8)] public int High;
    [FieldOffset(12)] public int WeightBits;
    [FieldOffset(16)] public long TotalBits;
    [FieldOffset(24)] public long MaskBits;
    [FieldOffset(32)] public int Last;
}

[StructLayout(LayoutKind.Explicit, Pack = 1, Size = 13)]
public struct Odd
{
    [FieldOffset(0)] public int Start;
    [FieldOffset(1)] public long Data;
    [FieldOffset(1)] public double Real;
    [FieldOffset(5)] public int High;
    [FieldOffset(9)] public int End;
}

public struct Envelope
{
    public int Header;
    public Sample First;
    public Sample Second;
}

public static class WideCases
{
    private static int Fold(long bits) => (int)bits * 31 + (int)(bits >> 32);

    private static int Score(Sample value)
    {
        SampleView view = default;
        view.Value = value;
        int code = view.First * 3 + view.Low * 5 + view.High * 7;
        code += view.WeightBits * 11 + Fold(view.TotalBits) * 13;
        return code + Fold(view.MaskBits) * 17 + view.Last * 19;
    }

    private static Sample ChangeCopy(Sample value, int amount)
    {
        value.Advance(amount);
        return value;
    }

    private static void Update(ref Sample value, int steps) => value.Advance(steps);

    public static int Packed(int x, int y) => Score(new Sample(x, y));
    public static int ReadTemporary(int x, int y) => Fold(new Sample(x, y).Ticks);
    public static int Zeroed(int x, int y)
    {
        Sample sample = new Sample(x, y);
        int before = Score(sample);
        sample = default;
        return before * 7 + Score(sample);
    }
    public static int Copy(int x, int y)
    {
        var original = new Sample(x, y);
        Sample changed = ChangeCopy(original, y);
        Update(ref original, x);
        return Score(original) * 31 + Score(changed);
    }
    public static int ByRef(int x, int y)
    {
        Envelope pair = default;
        pair.Header = x;
        pair.First = new Sample(x, y);
        pair.Second = pair.First;
        Update(ref pair.First, 3);
        pair.Second.Total = pair.First.Total * 2;
        pair.Second.Ticks = ~pair.Second.Ticks;
        return pair.Header + Score(pair.First) * 17 + Score(pair.Second);
    }
    public static int Box(int x, int y)
    {
        Sample value = new Sample(x, y);
        object box = value;
        Update(ref value, 29);
        Sample copy = (Sample)box;
        Update(ref copy, 7);
        return Score(value) + Score(copy) * 3 + Score((Sample)box) * 13;
    }
    public static int Reverse(int x, int y)
    {
        SampleView view = default;
        view.High = x;
        view.Low = y;
        view.TotalBits = 0x3ff0000000000000L | (uint)x;
        view.WeightBits = 0x3f800000 | (y & 0x7fffff);
        view.MaskBits = ~view.Value.Ticks;
        return Fold(view.Value.Ticks) + Fold((long)view.Value.Mask) * 5
            + (int)((view.Value.Total - 1) * 1125899906842624.0)
            + (int)(view.Value.Weight * 8388608f);
    }
    public static int Unaligned(int x, int y)
    {
        Odd item = default;
        item.Start = x;
        item.End = y;
        item.Data = ((long)y << 32) | (uint)x;
        item.High = item.High ^ x;
        return Fold(item.Data) + item.Start * 5 + item.End * 7;
    }
    public static int ZeroSign(int x, int y)
    {
        Odd value = default;
        value.Real = x < y ? -0.0 : 0.0;
        return (int)(value.Data >> 32) + (1.0 / value.Real < 0 ? -1 : 1);
    }
    public static int NaNPayload(int x, int y)
    {
        SampleView view = default;
        view.TotalBits = 0x7ff8000000000000L | (uint)x;
        view.WeightBits = 0x7fc00000 | (y & 0x3fffff);
        SampleView copy = default;
        copy.Value.Total = view.Value.Total;
        copy.Value.Weight = view.Value.Weight;
        return Fold(copy.TotalBits) + copy.WeightBits * 3;
    }
    public static unsafe int Sizes(int x, int y) =>
        sizeof(Sample) * x + sizeof(SampleView) * y + sizeof(Odd);

    public static int CheckedTotal(int x, int y)
    {
        Sample item = new Sample(x, y);
        return checked((int)item.Total);
    }
    public static int Divide(int x, int y)
    {
        Sample item = new Sample(x, y);
        return (int)(item.Ticks / y);
    }

    public static int ObjectField(int x, int y)
    {
        WideObject item = new WideObject();
        item.Data = (long)x + y;
        return (int)item.Data;
    }

    private static int ObjectScore(WideObject item)
    {
        WideParent parent = item;
        SampleView bits = default;
        bits.Value.Weight = item.Weight;
        bits.Value.Total = item.Total;
        int result = Fold(item.Data) + 3 * Fold((long)item.Mask) + 5 * bits.WeightBits
            + 7 * Fold(bits.TotalBits) + item.Tag * 11;
        bits.Value.Weight = parent.Weight;
        bits.Value.Total = parent.Total;
        return result + 13 * Fold(parent.Data) + 17 * bits.WeightBits
            + 19 * Fold(bits.TotalBits) + 23 * parent.Tag;
    }

    private static WideObject Create(int x, int y)
    {
        var item = new WideObject();
        WideParent parent = item;
        parent.Tag = x;
        parent.Data = ((long)x << 32) | (uint)y;
        parent.Weight = y * 0.5f - 0.25f;
        parent.Total = x - y * 0.125;
        item.Tag = y;
        item.Data = ((long)y << 32) | (uint)x;
        item.Weight = x * 0.5f + 0.25f;
        item.Total = y + x * 0.125;
        item.Mask = ~(ulong)item.Data;
        return item;
    }

    public static int ObjectZero(int x, int y)
    {
        WideObject item = Create(x, y);
        return ObjectScore(item) + 29 * ObjectScore(new WideObject());
    }

    public static int ObjectInherited(int x, int y)
    {
        WideObject item = Create(x, y);
        WideParent parent = item;
        parent.Data = ~parent.Data;
        parent.Weight = item.Weight * 0.25f;
        item.Total = parent.Total - item.Total;
        return ObjectScore(item);
    }

    public static int ObjectInstances(int x, int y)
    {
        WideObject first = Create(x, y);
        WideObject second = Create(y, ~x);
        WideParent alias = first;
        alias.Total = second.Total;
        first.Data = ~second.Data;
        second.Weight = alias.Weight;
        second.Mask = (ulong)first.Data;
        return 31 * ObjectScore(first) + ObjectScore(second);
    }

    public static int ObjectPayload(int x, int y)
    {
        SampleView raw = default;
        raw.WeightBits = x == 0 ? int.MinValue : 0x7fc00000 | (x & 0x3fffff);
        raw.TotalBits = y == 0 ? long.MinValue : 0x7ff8000000000000L | (uint)y;
        WideObject item = new WideObject();
        item.Weight = raw.Value.Weight;
        item.Total = raw.Value.Total;
        SampleView copy = default;
        copy.Value.Weight = item.Weight;
        copy.Value.Total = item.Total;
        // A 32-bit checksum alone can conceal a change in the other 64 bits.
        int expected = Fold(raw.TotalBits) + raw.WeightBits * 3;
        return copy.TotalBits == raw.TotalBits && copy.WeightBits == raw.WeightBits ? expected : ~expected;
    }

    public static int ObjectChecked(int x, int y) => checked((int)Create(x, y).Total);

    public static int ObjectReadNull(int x, int y)
    {
        WideObject item = x == 0 ? null : Create(x, y);
        return Fold(item.Data);
    }

    public static int ObjectWriteNull(int x, int y)
    {
        WideObject item = y == 0 ? null : new WideObject();
        item.Total = x * 0.25;
        return ObjectScore(item);
    }
}

public class WideParent
{
    public int Tag;
    public long Data;
    public float Weight;
    public double Total;
}

public sealed class WideObject : WideParent
{
    public new int Tag;
    public new long Data;
    public new float Weight;
    public new double Total;
    public ulong Mask;
}

public static class WideAddressCases
{
    private static int Increment(ref long value) => (int)++value;
    public static int Address(int x, int y)
    {
        Sample item = new Sample(x, y);
        return Increment(ref item.Ticks);
    }
    public static int ObjectAddress(int x, int y)
    {
        WideObject item = new WideObject();
        item.Data = (long)x + y;
        return Increment(ref item.Data);
    }
    private static int Weight(ref float value) => (int)value;
    private static int Total(ref double value) => (int)value;
    public static int WeightAddress(int x, int y)
    {
        WideObject item = new WideObject();
        item.Weight = x + y;
        return Weight(ref item.Weight);
    }
    public static int TotalAddress(int x, int y)
    {
        WideParent item = new WideObject();
        item.Total = x + y;
        return Total(ref item.Total);
    }
}
