using System;

public static class ByteLocals20Cases
{
    // Keep the operands in distinct narrow locals across several calls.
    public static int IntegralSbyte(int x)
    {
        sbyte a = (sbyte)(x % 127);
        sbyte b = -42;
        int h = Math.Min(a, b);
        h = h * 31 + Math.Max(a, b);
        h = h * 31 + Math.Clamp(a, b, (sbyte)67);
        h = h * 31 + Math.Abs(a);
        return h * 31 + Math.Sign(a);
    }

    public static int IntegralByte(int x)
    {
        byte a = unchecked((byte)x);
        byte b = 42;
        int h = Math.Min(a, b);
        h = h * 31 + Math.Max(a, b);
        return h * 31 + Math.Clamp(a, b, (byte)67);
    }
}
