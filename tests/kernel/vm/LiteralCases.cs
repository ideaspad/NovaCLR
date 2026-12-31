namespace Nova.Tests;

public static class LiteralCases
{
    private static int Exists(string value) => value is null ? 0 : 1;

#if MIRROR
    public static int First(int _) => Exists("mirror");
#else
    public static int First(int _) => Exists("source");
#endif

    public static int Empty(int _) => Exists("");
    public static int EmptyMatch(int _) => ReferenceEquals("", string.Empty) ? 1 : 0;
    public static int Shared(int _) => Exists("a\0中\ud800!");
    public static int Different(int _) => Exists("a\0中\ud801!");
    public static int Long(int _) => Exists(
        "0123456789012345678901234567890123456789012345678901234567891234");

    public static int ThrowMessage(int value)
    {
        try
        {
            if (value < 0)
                throw new System.Exception("a\0中\ud800!");
            return value;
        }
        catch (System.Exception error)
        {
            return error.HResult;
        }
    }

    private static int writes;

    private sealed class MarkerException : System.Exception
    {
        internal readonly int Tag;

        internal MarkerException(int value) : base("constructor")
        {
            Tag = value;
            ++writes;
        }
    }

    public static int ThrowCustom(int value)
    {
        writes = 0;
        try
        {
            throw new MarkerException(value);
        }
        catch (MarkerException error)
        {
            return error.Tag + 100 * writes;
        }
    }

    public static int ThrowRange(int value)
    {
        try
        {
            throw new System.ArgumentOutOfRangeException("count", "invalid");
        }
        catch (System.ArgumentException error)
        {
            return error.HResult;
        }
    }

    public static int ThrowNull(int value)
    {
        try
        {
            throw new System.ArgumentNullException("array", "missing");
        }
        catch (System.ArgumentNullException error)
        {
            return error.HResult;
        }
    }

    public static int ThrowOverflow(int value)
    {
        try
        {
            throw new System.OverflowException("overflow");
        }
        catch (System.ArithmeticException error)
        {
            return error.HResult;
        }
    }

    public static int ThrowInvalid(int value)
    {
        try
        {
            throw new System.InvalidOperationException("version");
        }
        catch (System.InvalidOperationException error)
        {
            return error.HResult;
        }
    }

    public static int ResourceFallback(int value)
    {
        try
        {
            throw new System.InvalidOperationException(value == 0 ? null : "version");
        }
        catch (System.InvalidOperationException error)
        {
            return error.HResult;
        }
    }

    private struct Entry
    {
        public object Value;
    }

    public static int FillRange(int start)
    {
        var values = new Entry[1];
        try
        {
            System.Array.Fill(values, new Entry { Value = new object() }, start, 1);
            return values[0].Value is null ? 0 : 1;
        }
        catch (System.ArgumentOutOfRangeException error)
        {
            return error.HResult;
        }
    }
}
