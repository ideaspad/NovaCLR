using System;
using Borrow;

public static class Entry
{
    public static int Edit32(int x)
    {
        float cell = x % 211 + 0.125f;
        float view = FloatBridge.Edit(ref cell, out float old, in cell);
        return (int)((view * 5 - old * 7 + cell) * 8);
    }

    public static int Edit64(int x)
    {
        double cell = x % 211 + 0.125;
        double view = FloatBridge.Edit(ref cell, out double old, in cell);
        return (int)((view * 5 - old * 7 + cell) * 8);
    }

    public static int Mixed(int x)
    {
        float a = x % 19 - 0.5f;
        double b = x % 31 + 0.125;
        double observed = FloatBridge.Mixed(ref a, ref b, out double prior, in a);
        return (int)((observed + prior * 2 + b * 3 + a * 7) * 8);
    }

    public static int Overlap(int x)
    {
        double cell = x % 37 + 0.125;
        FloatBridge.Overlap(ref cell);
        return (int)(cell * 8);
    }

    public static int Owned(int x) => (int)(FloatBridge.Owned(x % 29, x % 43) * 8);

    public static int Raw32(int x)
    {
        float cell = 0;
        FloatBridge.Assign(ref cell, BitConverter.Int32BitsToSingle(x));
        return BitConverter.SingleToInt32Bits(FloatBridge.Read(in cell));
    }

    public static int Raw64(int x)
    {
        double cell = 0;
        long bits = ((long)x << 32) | (((uint)x & 0x7fffffffu) >> 4);
        FloatBridge.Assign(ref cell, BitConverter.Int64BitsToDouble(bits));
        long observation = BitConverter.DoubleToInt64Bits(FloatBridge.Read(in cell));
        return unchecked((int)(observation ^ (observation >> 32)));
    }

    public static int TrigBits32(int x)
    {
        var pair = MathF.SinCos(BitConverter.Int32BitsToSingle(x));
        return BitConverter.SingleToInt32Bits(pair.Sin);
    }

    public static int TrigBits64(int x)
    {
        var pair = Math.SinCos(BitConverter.Int64BitsToDouble((long)x << 32));
        return (int)(BitConverter.DoubleToInt64Bits(pair.Sin) >> 32);
    }

    public static int Trig32(int x)
    {
        var pair = MathF.SinCos((x % 29) * 0.125f);
        return (int)(pair.Sin * 8192 + pair.Cos * 4096);
    }

    public static int Trig64(int x)
    {
        var pair = Math.SinCos((x % 29) * 0.125);
        return (int)(pair.Sin * 8192 + pair.Cos * 4096);
    }
}
