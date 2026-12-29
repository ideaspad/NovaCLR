#nullable disable
using System;
using System.Text;

public static class TextEnumeratorCases
{
    private static string Sample(int x)
    {
        if (x == 0) return "";
        if (x == 1) return "A\r\nB\rC\n";
        if (x == -1) return "x\v\fy\u0085\u2028z\u2029";
        if (x < 0) return "\ud800A\udc00\ud800";
        return "\U00010428\0\U0001f680\n\U0010ffff";
    }

    public static int StringRunes(int x)
    {
        var stream = Sample(x).EnumerateRunes();
        int hash = stream.Current.Value;
        while (stream.MoveNext())
        {
            var copy = stream.GetEnumerator();
            hash = unchecked(hash * 31 + stream.Current.Value);
            hash = unchecked(hash * 31 + (copy.MoveNext() ? copy.Current.Value : -1));
        }
        return hash ^ stream.Current.Value ^ (stream.MoveNext() ? 1 : 0);
    }

    public static int StringLoop(int x)
    {
        int hash = 17;
        foreach (Rune r in Sample(x).EnumerateRunes())
            hash = unchecked(hash * 31 + r.Value);
        return hash;
    }

    public static int SpanRunes(int x)
    {
        string padded = "x" + Sample(x) + "y";
        var stream = padded.AsSpan(1, padded.Length - 2).EnumerateRunes();
        int hash = stream.Current.Value;
        while (stream.MoveNext())
        {
            var copy = stream.GetEnumerator();
            hash = unchecked(hash * 31 + stream.Current.Value);
            hash = unchecked(hash * 31 + (copy.MoveNext() ? copy.Current.Value : -1));
        }
        return hash ^ stream.Current.Value ^ (stream.MoveNext() ? 1 : 0);
    }

    public static int MutableRunes(int x)
    {
        char[] data = Sample(x).AsSpan().ToArray();
        Span<char> view = data;
        var stream = MemoryExtensions.EnumerateRunes(view);
        int hash = 0;
        if (stream.MoveNext())
        {
            int first = stream.Current.Value;
            view[0] = 'A';
            if (view.Length > 1) view[1] = 'Z';
            hash = first + stream.Current.Value;
        }
        while (stream.MoveNext()) hash = unchecked(hash * 31 + stream.Current.Value);
        return hash;
    }

    public static int Lines(int x)
    {
        var stream = Sample(x).AsSpan().EnumerateLines();
        int hash = stream.Current.Length;
        while (stream.MoveNext())
        {
            var copy = stream.GetEnumerator();
            hash = unchecked(hash * 31 + (copy.MoveNext() ? copy.Current.Length : -1));
            ReadOnlySpan<char> line = stream.Current;
            hash = unchecked(hash * 31 + line.Length);
            for (int i = 0; i < line.Length; ++i) hash = unchecked(hash * 31 + line[i]);
        }
        return hash ^ stream.Current.Length ^ (stream.MoveNext() ? 1 : 0);
    }

    public static int MutableLines(int x)
    {
        char[] data = ("#A\n" + Sample(x) + "!").AsSpan().ToArray();
        Span<char> view = data.AsSpan(1, data.Length - 2);
        var stream = MemoryExtensions.EnumerateLines(view);
        if (!stream.MoveNext()) return -1;
        var line = stream.Current;
        view[0] = 'Z';
        if (view.Length > 2) view[2] = '\r';
        int hash = line[0];
        while (stream.MoveNext()) hash = unchecked(hash * 31 + stream.Current.Length + 1);
        return hash;
    }

    public static int CharacterClone(int x)
    {
        var iterator = Sample(x).GetEnumerator();
        var alias = iterator;
        if (!iterator.MoveNext()) return 0;
        var clone = (CharEnumerator)iterator.Clone();
        int hash = alias.Current + clone.Current;
        if (alias.MoveNext()) hash = unchecked(hash * 31 + iterator.Current);
        hash = unchecked(hash * 31 + clone.Current);
        clone.Reset();
        while (clone.MoveNext()) hash = unchecked(hash * 31 + clone.Current);
        iterator.Dispose();
        return hash;
    }

    public static int CharacterBounds(int x)
    {
        var it = Sample(x).GetEnumerator();
        int result = 0;
        try { return it.Current; }
        catch (InvalidOperationException) { result += 7; }
        while (it.MoveNext()) ++result;
        if (it.MoveNext()) return -1;
        try { return it.Current; }
        catch (InvalidOperationException) { result += 11; }
        it.Reset();
        return result + (it.MoveNext() ? it.Current : 0);
    }

    public static int Disposed(int x)
    {
        var it = Sample(x).GetEnumerator();
        it.MoveNext();
        it.Dispose();
        it.Reset();
        it.Dispose();
        try { return x < 0 ? it.Current : it.MoveNext() ? 1 : 0; }
        catch (NullReferenceException) { return 83; }
    }

    public static int Defaults(int x)
    {
        SpanLineEnumerator lines = default;
        SpanRuneEnumerator runes = default;
        StringRuneEnumerator text = default;
        if (lines.MoveNext() || runes.MoveNext()) return -1;
        int initial = lines.Current.Length + runes.Current.Value + text.Current.Value;
        try { return text.MoveNext() ? x : 1; }
        catch (NullReferenceException) { return initial + 71; }
    }
}
