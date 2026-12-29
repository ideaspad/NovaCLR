using System;

public static class ConvertibleNumericCases
{
    // Exercise all twelve receiver types at each interface call site.
    // Fold wide values by their bits so signedness and precision are observable.
    public static int Matrix(int value)
    {
        int hash = 17;
        for (int target = 0; target < 12; ++target)
        {
            for (int source = 0; source < 12; ++source)
            {
                IConvertible box = source switch
                {
                    0 => (IConvertible)(value != 0),
                    1 => (IConvertible)((char)value),
                    2 => (IConvertible)((sbyte)value),
                    3 => (IConvertible)((byte)value),
                    4 => (IConvertible)((short)value),
                    5 => (IConvertible)((ushort)value),
                    6 => (IConvertible)(value),
                    7 => (IConvertible)((uint)value),
                    8 => (IConvertible)((long)value * 130007L),
                    9 => (IConvertible)((ulong)(long)value * 130007UL),
                    10 => (IConvertible)(value == int.MaxValue ? float.NaN : value + 0.5f),
                    _ => (IConvertible)(value == int.MinValue ? double.NegativeInfinity : value + 0.5d),
                };
                if (source == 9) GC.Collect();
                int observed;
                try
                {
                    observed = target switch
                    {
                        0 => box.ToBoolean(null) ? 1 : 0,
                        1 => box.ToChar(null),
                        2 => box.ToSByte(null),
                        3 => box.ToByte(null),
                        4 => box.ToInt16(null),
                        5 => box.ToUInt16(null),
                        6 => box.ToInt32(null),
                        7 => (int)box.ToUInt32(null),
                        8 => Fold(box.ToInt64(null)),
                        9 => Fold((long)box.ToUInt64(null)),
                        10 => BitConverter.SingleToInt32Bits(box.ToSingle(null)),
                        _ => Fold(BitConverter.DoubleToInt64Bits(box.ToDouble(null))),
                    };
                }
                catch (OverflowException error)
                {
                    observed = error.HResult ^ error.Message.Length;
                }
                catch (InvalidCastException error)
                {
                    observed = error.HResult ^ error.Message.Length;
                }
                hash = unchecked(hash * 31 + observed);
            }
        }
        return hash;
    }

    private static int Fold(long n) => unchecked((int)n ^ (int)(n >> 32));
}
