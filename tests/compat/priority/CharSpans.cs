#nullable disable
using System;
using System.Text;

public static class CharSpanCases
{
    private static string Text(int x) => x == 0 ? "" : x == 1 ? " \0äAß " :
        x == -1 ? "\t\u2000\u3000\r" : x < 0 ? "\ud800X\udfff" : "\U00010400\U0001f680";

    public static int Parse(int x)
    {
        char value = 'x';
        string text = x == 0 ? null : x == 1 ? "\0" : x == -1 ? "\ud800" : Text(x);
        return char.TryParse(text, out value) ? value + 1 : -value;
    }

    public static int Character(int x)
    {
        char value = (char)x;
        object other = x == 0 ? null : (object)(char)(x & 0xff);
        return value.CompareTo('A') + value.CompareTo(other)
            + (value.Equals('X') ? 1 : 0) + (value.Equals(other) ? 2 : 0)
            + value.GetHashCode() + (int)value.GetTypeCode()
            + value.ToString()[0] + value.ToString(null)[0];
    }

    public static int WrongBox(int x)
    {
        char value = (char)x;
        try { return value.CompareTo((object)x); }
        catch (ArgumentException) { return value.Equals((object)x) ? 1 : 2; }
    }

    public static int Array(int x)
    {
        char[] units = new char[4];
        units[0] = (char)x;
        units[1] = 'ä';
        units[2] = '\ud800';
        units[3] = 'z';
        Span<char> view = units;
        ReadOnlySpan<char> whole = units;
        ReadOnlySpan<char> read = view;
        view[1] = (char)(x + 17);
        if (whole.Length != units.Length || read[1] != units[1] || view.IsEmpty || whole.IsEmpty) return -1;
        char.TryParse("a", out view[3]);
        return view.Length + read[0] + units[1] + whole[2] + units[3];
    }

    public static int Constructors(int x)
    {
        char[] units = new char[5];
        var all = new Span<char>(units);
        var slice = new Span<char>(units, 1, 3);
        var read = new ReadOnlySpan<char>(units);
        var part = new ReadOnlySpan<char>(units, 1, 3);
        slice.Fill((char)x);
        slice.Slice(1).Clear();
        all.Slice(2, 2).Fill('Y');
        char[] copied = part.Slice(0, 2).ToArray();
        char[] clone = all.ToArray();
        if (copied.Length != 2 || clone.Length != 5) return -1;
        all.Clear();
        return copied[0] + 2 * copied[1] + clone[3] + read.Slice(1)[0];
    }

    public static int Overlap(int x)
    {
        char[] data = new char[6];
        Span<char> target = data.AsSpan();
        target.Fill((char)x);
        target[0] = 'x';
        target[1] = 'y';
        target[2] = 'z';
        target.Slice(0, 4).CopyTo(data.AsSpan(1));
        ReadOnlySpan<char> source = target.Slice(1);
        source.CopyTo(data.AsSpan(0, 5));
        if (source.TryCopyTo(target.Slice(4)) || target.TryCopyTo(target.Slice(2))) return -1;
        return target[0] + target[1] * 2 + target[2] * 3 + target[3] * 4 + target[4] * 5;
    }

    public static int SliceText(int x)
    {
        string value = "A" + Text(x) + "Z";
        ReadOnlySpan<char> left = value.AsSpan(1);
        ReadOnlySpan<char> mid = value.AsSpan(1, value.Length - 2);
        ReadOnlySpan<char> right = value.AsSpan(^1);
        ReadOnlySpan<char> range = value.AsSpan(1..^1);
        if (mid != range || !(left.Slice(0, mid.Length) == mid)) return -1;
        return left.Length + right[0] + (mid.IsEmpty ? 0 : mid[0]);
    }

    public static int Trim(int x)
    {
        ReadOnlySpan<char> value = Text(x);
        ReadOnlySpan<char> chars = " X";
        int hash = value.Trim().Length + 3 * value.TrimStart().Length + 7 * value.TrimEnd().Length;
        hash += value.Trim(' ').Length + value.TrimStart(' ').Length + value.TrimEnd(' ').Length;
        hash += value.Trim(chars).Length + value.TrimStart(chars).Length + value.TrimEnd(chars).Length;
        Span<char> copy = value.ToArray();
        return hash + copy.Trim().Length + copy.TrimStart().Length + copy.TrimEnd().Length
            + (value.IsWhiteSpace() ? 100 : 0);
    }

    public static int Search(int x)
    {
        ReadOnlySpan<char> value = Text(x);
        ReadOnlySpan<char> needle = x == 0 ? "" : x == 1 ? "Äa" : x == -1 ? "\r" : x < 0 ? "x" : "\U00010428";
        return value.CompareTo(needle, StringComparison.Ordinal) + 3 * value.IndexOf(needle, StringComparison.OrdinalIgnoreCase)
            + 5 * value.LastIndexOf(needle, StringComparison.OrdinalIgnoreCase) + (value.Contains(needle, StringComparison.OrdinalIgnoreCase) ? 7 : 0)
            + (value.StartsWith(needle, StringComparison.OrdinalIgnoreCase) ? 11 : 0) + (value.EndsWith(needle, StringComparison.OrdinalIgnoreCase) ? 13 : 0)
            + (value.Equals(needle, StringComparison.OrdinalIgnoreCase) ? 17 : 0);
    }

    public static int CaseMap(int x)
    {
        ReadOnlySpan<char> s = Text(x);
        char[] a = new char[s.Length + 1];
        char[] b = new char[s.Length + 1];
        int upper = s.ToUpperInvariant(a);
        int lower = s.ToLowerInvariant(b);
        int hash = upper + 3 * lower;
        for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + a[i] + 7 * b[i]);
        return hash;
    }

    public static int Encode16(int x)
    {
        Rune scalar = new Rune(x == 0 ? 0 : x == 1 ? 0xffff : x == -1 ? 0x10000 : x < 0 ? 0x1f680 : 0x10ffff);
        char[] array = new char[4];
        Span<char> target = array.AsSpan(1, 2);
        int count = scalar.EncodeToUtf16(target);
        if (!scalar.TryEncodeToUtf16(target, out int written) || count != written) return -1;
        ReadOnlySpan<char> view = target.Slice(0, count);
        int status = (int)Rune.DecodeFromUtf16(view, out Rune first, out int used);
        return first.Value + count * 3 + status * 5 + used;
    }

    public static int Short16(int x)
    {
        var scalar = new Rune(x < 0 ? 0x1f680 : 0);
        char[] array = new char[2];
        array[0] = 'Q';
        Span<char> target = array.AsSpan(0, scalar.Utf16SequenceLength - 1);
        if (scalar.TryEncodeToUtf16(target, out int written) || written != 0) return -1;
        try { return scalar.EncodeToUtf16(target); }
        catch (ArgumentException) { return array[0]; }
    }

    public static int InvalidRange(int x)
    {
        try { return Text(x).AsSpan(x, int.MaxValue).Length; }
        catch (ArgumentOutOfRangeException) { return 17; }
    }

    public static int NullIndex(int x)
    {
        string text = x == 1 ? "abc" : null;
        char[] data = x == 1 ? new char[3] : null;
        Index start = x < 0 ? ^0 : x == 0 ? 0 : 1;
        int length = 0;
        try { length = text.AsSpan(start).Length; }
        catch (ArgumentOutOfRangeException) { length = 23; }
        try { return length + data.AsSpan(start).Length; }
        catch (ArgumentNullException) { return length + 31; }
    }

    public static int NullRange(int x)
    {
        string text = x == 1 ? "abc" : null;
        char[] data = x == 1 ? new char[3] : null;
        Range range = x < 0 ? 0..^0 : x == 0 ? 0..0 : 0..1;
        int length = 0;
        try { length = text.AsSpan(range).Length; }
        catch (ArgumentNullException) { length = 37; }
        try { return length + data.AsSpan(range).Length; }
        catch (ArgumentNullException) { return length + 41; }
    }

    public static int ShortOrOverlapping(int x)
    {
        char[] data = new char[3];
        data[0] = 'x';
        data[1] = 'y';
        Span<char> target = data.AsSpan(0, x & 1);
        ReadOnlySpan<char> source = data;
        if (target != data.AsSpan(0, target.Length) || target == data.AsSpan(1, target.Length)) return -1;
        try { return source.ToUpperInvariant(target); }
        catch (InvalidOperationException) { return data[0] + data[1]; }
    }
}
