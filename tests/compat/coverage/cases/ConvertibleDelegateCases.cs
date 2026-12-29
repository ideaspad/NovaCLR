using System;
using System.Globalization;

public static class ConvertibleDelegateCases
{
    private delegate long Wide(IFormatProvider provider);
    private delegate bool Logical(IFormatProvider provider);
    private delegate double Real(IFormatProvider provider);

    public static int Identity(int value)
    {
        IConvertible box = value;
        Func<IFormatProvider, int> read = box.ToInt32;
        GC.Collect();
        return ReferenceEquals(read.Target, box) ? read(CultureInfo.InvariantCulture) : ~value;
    }

    public static int Shared(int value)
    {
        IConvertible box = value < 0 ? (IConvertible)(long)value : (IConvertible)(char)value;
        Func<IFormatProvider, int> read = box.ToInt32;
        GC.Collect();
        return unchecked(read(null) * 31 + box.ToInt32(NumberFormatInfo.InvariantInfo));
    }

    public static int Multiple(int value)
    {
        IConvertible left = (long)value;
        IConvertible right = (byte)(value ^ 35);
        Func<IFormatProvider, int> a = left.ToInt32;
        Func<IFormatProvider, int> b = right.ToInt32;
        var both = a + b;
        GC.Collect();
        return unchecked(both(null) * 31 + (both - b)(NumberFormatInfo.InvariantInfo));
    }

    public static int Reassigned(int value)
    {
        IConvertible box = (long)value * 130007L;
        Wide read = box.ToInt64;
        Real floating = box.ToDouble;
        box = value != 0;
        Logical flag = box.ToBoolean;
        GC.Collect();
        long n = read(null) ^ BitConverter.DoubleToInt64Bits(floating(NumberFormatInfo.InvariantInfo));
        return unchecked((int)(n ^ (n >> 32)) + (flag(null) ? 1 : 0));
    }

    public static int Overflow(int value)
    {
        IConvertible box = (ulong)(long)value;
        Func<IFormatProvider, int> read = box.ToInt32;
        try
        {
            return read(new NumberFormatInfo());
        }
        catch (OverflowException error)
        {
            GC.Collect();
            return error.HResult ^ error.Message.Length;
        }
    }

    public static int Invalid(int value)
    {
        IConvertible box = (char)value;
        Logical read = box.ToBoolean;
        try
        {
            return read(null) ? 1 : 0;
        }
        catch (InvalidCastException error)
        {
            GC.Collect();
            return error.HResult ^ error.Message.Length ^ box.ToInt32(null);
        }
    }

    public static int MissingTarget(int value)
    {
        IConvertible box = null;
        try
        {
            Func<IFormatProvider, int> read = box.ToInt32;
            return read(null);
        }
        catch (NullReferenceException error)
        {
            return error.HResult ^ value;
        }
    }

    public static int MissingDelegate(int value)
    {
        Func<IFormatProvider, int> read = null;
        try
        {
            return read(null);
        }
        catch (NullReferenceException error)
        {
            return error.HResult ^ value;
        }
    }

    // Used by the native lifetime check with a shared image and two
    // independent entry plans. No target graph survives in the field.
    private static Func<IFormatProvider, int> saved;

    internal static int Save(int value)
    {
        IConvertible box = (long)value;
        saved = box.ToInt32;
        GC.Collect();
        return value;
    }

    internal static int Restore(int value)
    {
        GC.Collect();
        return saved(NumberFormatInfo.InvariantInfo) ^ value;
    }
}
