using System;

public static class ConvertibleCases
{
    public static int BooleanToInt32(int value)
    {
        return ((IConvertible)(value != 0)).ToInt32(null);
    }

    public static int BooleanToInt64(int value)
    {
        return Fold(((IConvertible)(value != 0)).ToInt64(null));
    }

    public static int BooleanToBoolean(int value)
    {
        return ((IConvertible)(value != 0)).ToBoolean(null) ? 1 : 0;
    }

    public static int CharToInt32(int value)
    {
        return ((IConvertible)(char)value).ToInt32(null);
    }

    public static int CharToInt64(int value)
    {
        return Fold(((IConvertible)(char)value).ToInt64(null));
    }

    public static int CharToBoolean(int value)
    {
        try
        {
            return ((IConvertible)(char)value).ToBoolean(null) ? 1 : 0;
        }
        catch (InvalidCastException error)
        {
            return error.HResult ^ error.Message.Length;
        }
    }

    public static int Int32ToInt32(int value)
    {
        return ((IConvertible)value).ToInt32(null);
    }

    public static int Int32ToInt64(int value)
    {
        return Fold(((IConvertible)value).ToInt64(null));
    }

    public static int Int32ToBoolean(int value)
    {
        return ((IConvertible)value).ToBoolean(null) ? 1 : 0;
    }

    public static int Int64ToInt32(int value)
    {
        try
        {
            return ((IConvertible)(unchecked((long)value * 130007L))).ToInt32(null);
        }
        catch (OverflowException error)
        {
            return error.HResult ^ error.Message.Length;
        }
    }

    public static int Int64ToInt64(int value)
    {
        return Fold(((IConvertible)(unchecked((long)value * 130007L))).ToInt64(null));
    }

    public static int Int64ToBoolean(int value)
    {
        return ((IConvertible)(unchecked((long)value * 130007L))).ToBoolean(null) ? 1 : 0;
    }

    public static int Mixed(int value)
    {
        int flag = ((IConvertible)(value != 0)).ToInt32(null);
        int code = ((IConvertible)(char)value).ToInt32(null);
        int word = ((IConvertible)value).ToInt32(null);
        int wide = ((IConvertible)(long)(short)value).ToInt32(null);
        return unchecked(flag + code * 3 + word * 5 + wide * 7);
    }

    public static int Resume(int value)
    {
        try
        {
            return ((IConvertible)(char)value).ToBoolean(null) ? 1 : 0;
        }
        catch (InvalidCastException error) when (Collected(error))
        {
            return ((IConvertible)value).ToBoolean(null) ? error.Message.Length : error.HResult;
        }
    }

    private static bool Collected(InvalidCastException error)
    {
        GC.Collect();
        return error.Message.Length > 0;
    }

    public static int Branch(int value)
    {
        return (value < 0
            ? value == -1 ? (IConvertible)(char)value : (IConvertible)(long)value
            : value == 1 ? (IConvertible)(value != 0) : (IConvertible)value).ToInt32(null);
    }

    public static int Retained(int value)
    {
        IConvertible box = value < 0 ? (IConvertible)(long)value : (IConvertible)(char)value;
        GC.Collect();
        long number = box.ToInt64(null);
        GC.Collect();
        return unchecked(Fold(number * 130007L) + box.ToInt32(null));
    }

    private static int Fold(long value) => unchecked((int)(value ^ (value >> 32)));
}
