using System;
using System.Drawing;
using System.IO;
using System.Runtime.Intrinsics;

internal static class ExtraMembers
{
    extension(int value)
    {
        public int Twice => unchecked(value * 2);
        public int Lane => Vector128.GetElement(Vector128.Create(value), 3);
        public int AsPoint => new Point(value, unchecked(value + 1)).Y;
        public int FirstChar
        {
            get
            {
                using var reader = new StringReader((value & 1) == 0 ? "A" : "Z");
                return reader.Read();
            }
        }
    }
}

public static class CombinedLanguageCases
{
    private sealed class Counter
    {
        public int Calls;
        public int Total { get; set => field = unchecked(value + 7); }

        public int Next(int value)
        {
            Calls++;
            return value;
        }
    }

    public static int LaneProperty(int x) => x.Lane.Twice ^ x.AsPoint;
    public static int ReaderProperty(int x) => x.FirstChar + x.Twice;
    public static int Assignment(int x)
    {
        var effects = new Counter();
        Counter receiver = (x & 1) != 0 ? effects : null;
        receiver?.Total = effects.Next(x.Lane);
        return effects.Total ^ (effects.Calls << 8);
    }

    public static int Compound(int x)
    {
        var effects = new Counter { Total = x };
        Counter receiver = x < 0 ? null : effects;
        receiver?.Total += effects.Next(x.AsPoint);
        return effects.Total ^ (effects.Calls << 9);
    }

    public static int StaticCharacters(int x)
    {
        var units = new[] { 'A', '\u754c', '\u03a9' };
        ReadOnlySpan<char> span = units;
        return span[(x & 3) % 3] + x.Twice;
    }

    public static int ReleaseOnExit(int x)
    {
        var reader = new StringReader("abc");
        int value = 0;
        using (reader)
        {
            value = reader.Read();
        }
        try
        {
            return reader.Read();
        }
        catch (ObjectDisposedException)
        {
            return value ^ x;
        }
    }

    public static int ReleaseOnThrow(int x)
    {
        TextReader reader = TextReader.Synchronized(new StringReader("xyz"));
        try
        {
            using (reader)
            {
                if (x < 0) throw new InvalidOperationException();
            }
        }
        catch (InvalidOperationException)
        {
            x ^= 0x55;
        }
        try
        {
            return reader.Peek();
        }
        catch (ObjectDisposedException)
        {
            return x + 23;
        }
    }
}
