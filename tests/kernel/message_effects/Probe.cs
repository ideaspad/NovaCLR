using System;

namespace Lazy;

public static class Probe
{
    public sealed class ReadError : Exception
    {
        public ReadError() : base("reader") { }
    }

    private sealed class Notice : Exception
    {
        internal Notice() : base("stored") { }

        public override string Message
        {
            get
            {
                ++calls;
                if (calls == 1)
                {
                    if (fails)
                        throw new ReadError();
                    return "A\0\uD800";
                }
                return "BC\uDC00\0";
            }
        }
    }

    private static Notice value;
    private static int calls;
    private static int finishes;
    private static int faults;
    private static bool fails;
    private static ReadError fault;
    private static string text;
#if SNAPSHOT
    private static char[] units;
#endif

    public static int Begin(int input)
    {
        calls = finishes = faults = 0;
        fault = null;
        text = null;
        fails = input != 0;
        value = new Notice();
        return calls;
    }

    public static int Read()
    {
        text = null;
        fault = null;
#if SNAPSHOT
        units = null;
#endif
        try
        {
            text = value.Message;
#if SNAPSHOT
            units = text.AsSpan().ToArray();
#endif
            return text.Length;
        }
        catch (ReadError ex)
        {
            fault = ex;
            ++faults;
            return -1;
        }
        finally
        {
            ++finishes;
        }
    }

    public static int State() => calls * 100 + finishes * 10 + faults;

    public static int Code() => fault == null ? 0 : fault.HResult;

#if SNAPSHOT
    public static int Unit(int index) => units[index];
#endif

    // Only the independent Microsoft reader uses these checks.
    public static string SavedText => text;

    public static Exception Original => value;
}
