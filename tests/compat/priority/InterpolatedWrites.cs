#nullable disable
using System;
using System.Runtime.CompilerServices;
using System.Text;

public static class InterpolatedWriteCases
{
    private static string Input(int x)
    {
        if (x == 0) return null;
        if (x == 1) return "";
        if (x < 0) return "\uD83D\uDE80";
        return "A\0b";
    }

    private static int Hash(string s)
    {
        int hash = s.Length;
        for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
        return hash;
    }

    private static int Result(char[] buffer, int ok, int length)
    {
        int hash = ok != 0 ? length + 1 : ~length;
        for (int i = 0; i < buffer.Length; ++i) hash = unchecked(hash * 31 + buffer[i]);
        return hash;
    }

    public static int Write(int x)
    {
        var a = new char[128];
        Span<char> s = a;
        bool ok = s.TryWrite($"<{x}> {x,-8} {x:X8} {x,12:D6} {Input(x)} {Input(x),-4}", out int count);
        return Result(a, ok ? 1 : 0, count);
    }

    public static int Provider(int x)
    {
        var a = new char[80];
        Span<char> s = a;
        bool ok = s.TryWrite(null, $"[{(char)x}|{(uint)x:x}|{(long)x}|{(byte)x:B8}|{x < 1}]", out int count);
        return Result(a, ok ? 1 : 0, count);
    }

    public static int Boundaries(int x)
    {
        int hash = 0;
        for (int i = 0; i < 12; ++i)
        {
            var a = new char[i];
            Span<char> s = a;
            bool ok = s.TryWrite($"_[{x,5}]_", out int count);
            hash = unchecked(hash * 31 + Result(a, ok ? 1 : 0, count));
        }
        return hash;
    }

    public static int Skipped(int x)
    {
        var a = new char[x & 3];
        Span<char> s = a;
        int visits = 0;
        bool ok = s.TryWrite($"!{++visits,4}:{++visits}", out int count);
        return Result(a, ok ? 1 : 0, count) ^ visits;
    }

    public static int Manual(int x)
    {
        var a = new char[64];
        Span<char> s = a;
        var h = new MemoryExtensions.TryWriteInterpolatedStringHandler(1, 4, s, null, out bool enabled);
        if (!enabled) return -1;
        h.AppendFormatted(Input(x), 5, null);
        h.AppendFormatted((object)Input(x), -5, null);
        h.AppendFormatted((ReadOnlySpan<char>)Input(x), 4, null);
        h.AppendFormatted((ReadOnlySpan<char>)Input(x));
        bool ok = s.TryWrite(null, ref h, out int count);
        return Result(a, ok ? 1 : 0, count);
    }

    public static int Sticky(int x)
    {
        var a = new char[4];
        Span<char> s = a;
        var h = new MemoryExtensions.TryWriteInterpolatedStringHandler(0, 1, s, out bool enabled);
        if (!enabled || h.AppendLiteral("abcdef")) return -1;
        if (!h.AppendFormatted((char)x)) return -2;
        bool ok = s.TryWrite(ref h, out int count);
        return Result(a, ok ? 1 : 0, count);
    }

    public static int ShortAlignment(int x)
    {
        int hash = x;
        for (int i = 0; i < 8; ++i)
        {
            var a = new char[i];
            Span<char> s = a;
            var h = new MemoryExtensions.TryWriteInterpolatedStringHandler(0, 1, s, out bool enabled);
            if (!enabled) return -1;
            bool first = x < 0 ? h.AppendFormatted((ReadOnlySpan<char>)"xy", 5, null)
                               : h.AppendFormatted("xy", 5, null);
            bool next = h.AppendLiteral("!");
            bool ok = s.TryWrite(ref h, out int written);
            hash = unchecked(hash * 31 + Result(a, ok ? 1 : 0, written) + (first ? 1 : 0) + (next ? 2 : 0));
        }
        return hash;
    }

    public static int IntArrays(int x)
    {
        var values = new int[3];
        values[0] = x;
        values[2] = ~x;
        var b = new StringBuilder();
        b.AppendJoin<int>('!', values).AppendJoin<int>(Input(x), values);
        return Hash(b.ToString());
    }

    public static int ExplicitText(int x)
    {
        var h = new DefaultInterpolatedStringHandler(3, 1);
        h.AppendFormatted(Input(x), 8, null);
        var b = new StringBuilder();
        var a = new StringBuilder.AppendInterpolatedStringHandler(3, 1, b);
        a.AppendFormatted(Input(x), -8, null);
        return Hash(h.ToStringAndClear()) ^ Hash(b.ToString());
    }

    public static int Text(int x)
    {
        var h = new DefaultInterpolatedStringHandler(0, 1);
        h.AppendFormatted(x);
        var text = h.Text;
        return text.Length * 31 + text[0];
    }

    public static int Memory(int x)
    {
        var data = new char[3];
        data[0] = 'A';
        data[1] = (char)x;
        data[2] = 'B';
        ReadOnlyMemory<char> memory = data;
        var b = new StringBuilder();
        return Hash(b.Append(memory).ToString());
    }
}
