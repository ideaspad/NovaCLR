using System;
using System.Globalization;

public static class ConvertibleProviderCases
{
    // Exercise all twelve receiver types at each interface call site.
    // Fold wide values by their bits so signedness and precision are observable.
    public static int Matrix(int value)
    {
        IFormatProvider provider = value switch
        {
            0 => CultureInfo.InvariantCulture,
            1 => NumberFormatInfo.InvariantInfo,
            -1 => CultureInfo.InvariantCulture.NumberFormat,
            int.MinValue => new NumberFormatInfo(),
            _ => NumberFormatInfo.ReadOnly(new NumberFormatInfo()),
        };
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
                        0 => box.ToBoolean(provider) ? 1 : 0,
                        1 => box.ToChar(provider),
                        2 => box.ToSByte(provider),
                        3 => box.ToByte(provider),
                        4 => box.ToInt16(provider),
                        5 => box.ToUInt16(provider),
                        6 => box.ToInt32(provider),
                        7 => (int)box.ToUInt32(provider),
                        8 => Fold(box.ToInt64(provider)),
                        9 => Fold((long)box.ToUInt64(provider)),
                        10 => BitConverter.SingleToInt32Bits(box.ToSingle(provider)),
                        _ => Fold(BitConverter.DoubleToInt64Bits(box.ToDouble(provider))),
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

    private delegate int ReadNumber(int value, IFormatProvider provider);

    private static int Forward(int value, IFormatProvider provider) =>
        ((IConvertible)value).ToInt32(provider) + NumberFormatInfo.GetInstance(provider).NumberDecimalDigits;

    public static int Shared(int value)
    {
        var format = new NumberFormatInfo();
        format.NumberDecimalDigits = value & 7;
        ReadNumber callback = new ReadNumber(Forward);
        int first = Forward(value, format);
        GC.Collect();
        format.NumberDecimalDigits = (value ^ 3) & 7;
        return unchecked(first * 31 + callback(value, format));
    }

    public static int Inline(int value) =>
        ((IConvertible)value).ToInt32(CultureInfo.InvariantCulture);

    public static int Direct(int value) => Forward(value, NumberFormatInfo.InvariantInfo);

    private static int ReadPrecision(IFormatProvider provider) =>
        ((IConvertible)(short)NumberFormatInfo.GetInstance(provider).NumberDecimalDigits).ToInt32(provider);

    public static int Generic(int value)
    {
        var format = new NumberFormatInfo();
        format.NumberDecimalDigits = (value ^ 6) & 7;
        var read = new Func<int, IFormatProvider, int>(Forward);
        var precision = new Func<IFormatProvider, int>(ReadPrecision);
        GC.Collect();
        return unchecked(precision(format) * 37 + read(value, format));
    }

    public static int Frozen(int value)
    {
        CultureInfo provider = new CultureInfo("");
        provider.NumberFormat.NumberDecimalDigits = value & 7;
        return Forward(value, CultureInfo.ReadOnly(provider));
    }

    public static int Spilled(int value)
    {
        IFormatProvider provider = value == 1 ? null :
            value < 0 ? NumberFormatInfo.InvariantInfo : CultureInfo.InvariantCulture;
        return Forward(value, provider);
    }

    private static int Fold(long n) => unchecked((int)n ^ (int)(n >> 32));
}
