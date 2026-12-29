#nullable disable
using System;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Text;

internal sealed class CapturedFormatArgument
{
    internal static int Runs;
    internal static int Last;
    internal int Value;

    internal CapturedFormatArgument(int value) => Value = value;

    ~CapturedFormatArgument()
    {
        Runs++;
        Last = Value;
    }
}

public static class MoreFormatCases
{
    private static string Input(int x)
    {
        if (x == 0) return null;
        if (x == 1) return "";
        if (x < 0) return "\uD83D\uDE80";
        return "a\0\uDC00";
    }

    private static int Hash(string s)
    {
        int hash = s.Length;
        for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
        return hash;
    }

    public static int Compiler(int x)
    {
        FormattableString f = $"[{x,6:D4}]:{Input(x)}";
        return Hash(f.Format) * 31 + f.ArgumentCount + Hash(FormattableString.Invariant(f));
    }

    public static int Culture(int x)
    {
        FormattableString f = $"<{x:X8}> {Input(x),-6}";
        int a = Hash(f.ToString());
        int b = Hash(f.ToString(null));
        int c = Hash(f.ToString(CultureInfo.InvariantCulture));
        return unchecked(a * 31 + b * 17 + c + Hash(FormattableString.CurrentCulture(f)));
    }

    public static int LiveArguments(int x)
    {
        object[] values = new object[2];
        values[0] = x;
        values[1] = Input(x);
        var f = FormattableStringFactory.Create("{0}:{1}:{0}", values);
        if ((int)f.GetArgument(0) != x) return -1;
        object[] alias = f.GetArguments();
        alias[0] = ~x;
        if ((int)values[0] != ~x) return -2;
        values[1] = "after";
        return Hash(FormattableString.Invariant(f));
    }

    public static int AfterCollection(int x)
    {
        FormattableString f = $"#{x:X4} {Input(x)}";
        GC.Collect();
        return Hash(f.ToString(null)) + (int)f.GetArgument(0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static FormattableString Capture(int x)
    {
        var values = new object[1];
        values[0] = new CapturedFormatArgument(x);
        return FormattableStringFactory.Create("{0}", values);
    }

    private static int Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return CapturedFormatArgument.Runs;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadArgument(FormattableString f, int earlier)
    {
        int during = Drain();
        var item = (CapturedFormatArgument)f.GetArgument(0);
        return item.Value ^ earlier ^ during;
    }

    // The first collection sees the format only on the evaluation stack,
    // the second only in the callee. No argument root may outlive that call.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int UseArgument(int x) => ReadArgument(Capture(x), Drain());

    public static int ReleaseArgument(int x)
    {
        Drain();
        CapturedFormatArgument.Runs = 0;
        CapturedFormatArgument.Last = 0;
        int observed = UseArgument(x);
        int runs = Drain();
        if (observed != x || runs != 1 || CapturedFormatArgument.Last != x) return 0;
        return Drain();
    }

    public static int Deferred(int x)
    {
        var values = new object[1];
        values[0] = x;
        var f = FormattableStringFactory.Create("{", values);
        int result = f.Format.Length;
        try { result += f.ToString(null).Length; }
        catch (FormatException) { result += 2; }
        try { result += (int)f.GetArgument(-1); }
        catch (IndexOutOfRangeException) { result += 4; }
        try { result += (int)f.GetArgument(1); }
        catch (IndexOutOfRangeException) { result += 8; }
        try { result += FormattableString.Invariant(null).Length; }
        catch (ArgumentNullException) { result += 16; }
        try { result += FormattableStringFactory.Create(null, values).ArgumentCount; }
        catch (ArgumentNullException) { result += 32; }
        try { result += FormattableStringFactory.Create("x", null).ArgumentCount; }
        catch (ArgumentNullException) { result += 64; }
        return result;
    }

    private static int Chunks(StringBuilder builder)
    {
        int sum = 0;
        foreach (ReadOnlyMemory<char> part in builder.GetChunks())
        {
            sum = unchecked(sum * 31 + part.Length + 1);
            ReadOnlySpan<char> chars = part.Span;
            for (int i = 0; i < chars.Length; ++i) sum = unchecked(sum * 131 + chars[i]);
        }
        return sum;
    }

    public static int Boundaries(int x)
    {
        var b = new StringBuilder(2);
        int a = Chunks(b);
        b.Append("ab").Append("cd").Append("efgh").Append("ijk").Append(Input(x));
        int c = Chunks(b);
        b.Insert(1, "--");
        int d = Chunks(b);
        b.Remove(1, 3);
        int e = Chunks(b);
        b.Length = 5;
        int f = Chunks(b);
        return unchecked(a * 3 + c * 5 + d * 7 + e * 11 + f * 13 + Chunks(b.Clear()));
    }

    public static int Cursor(int x)
    {
        var b = new StringBuilder(1).Append("abcdef").Append(Input(x));
        var e = b.GetChunks();
        int sum = 0;
        try { sum += e.Current.Length; }
        catch (InvalidOperationException) { sum += 3; }
        if (!e.MoveNext()) return -1;
        var copy = e.GetEnumerator();
        if (!copy.MoveNext()) return -2;
        sum += e.Current.Length * 17 + copy.Current.Length * 31;
        while (e.MoveNext()) sum = unchecked(sum * 19 + e.Current.Length);
        return e.MoveNext() ? -3 : sum + e.Current.Length;
    }

    public static int ManyChunks(int x)
    {
        var b = new StringBuilder(1);
        for (int i = 0; i < 300; ++i) b.Append((char)(x + i));
        return Chunks(b);
    }
}
