using System;
using System.Globalization;

public static class GlobalText32Cases
{
    private static int Mix(int h, int x) => unchecked(h * 31 + x);

    private static int Hash(string text, int h)
    {
        for (int i = 0; i < text.Length; ++i) h = Mix(h, text[i]);
        return Mix(h, text.Length);
    }

    private static string Text(int x) => x < 0 ? "a\u0301\ud800\ud83d\udca1\r\n" :
        x > 0 ? "X\ud83c\udde8\ud83c\uddf3\ud83d\udc69\u200d\ud83d\udcbbB" : "A\u1100\u1161\u11a8e\u0301";

    public static int TextElements(int x)
    {
        var info = new StringInfo(Text(x));
        var alias = info;
        int n = info.LengthInTextElements;
        int h = Hash(info.String, n);
        for (int i = 0; i < n; ++i)
        {
            h = Hash(info.SubstringByTextElements(i), h);
            h = Hash(info.SubstringByTextElements(i, 1), h);
            h = Hash(info.SubstringByTextElements(i, 0), h);
        }
        alias.String = x == 0 ? "" : "a\u0301\r\n";
        return Hash(info.String, Mix(h, info.LengthInTextElements));
    }

    public static int TextIdentity(int x)
    {
        var a = new StringInfo();
        var b = new StringInfo("");
        int h = a.Equals(b) ? 1 : 2;
        b.String = Text(x);
        h = Mix(h, a.Equals(b) ? 3 : 5);
        a.String = Text(x);
        return Mix(h, a.GetHashCode() == b.GetHashCode() ? 7 : 11);
    }

    private static int Walk(TextElementEnumerator it, int h)
    {
        while (it.MoveNext())
        {
            h = Mix(h, it.ElementIndex);
            h = Hash(it.GetTextElement(), h);
            h = Hash((string)it.Current, h);
        }
        it.Reset();
        return it.MoveNext() ? Hash(it.GetTextElement(), h) : h;
    }

    public static int TextIterator(int x)
    {
        string text = Text(x);
        int h = Walk(StringInfo.GetTextElementEnumerator(text), x);
        h = Walk(StringInfo.GetTextElementEnumerator(text, x == 0 ? 1 : 2), h);
        return Walk(StringInfo.GetTextElementEnumerator(text, text.Length), h);
    }

    public static int TextIteratorState(int x)
    {
        var it = StringInfo.GetTextElementEnumerator(x < 0 ? "" : Text(x));
        int h = x;
        try { h += it.ElementIndex; }
        catch (InvalidOperationException) { h += 17; }
        while (it.MoveNext()) ++h;
        try { h += it.GetTextElement().Length; }
        catch (InvalidOperationException) { h += 19; }
        it.Reset();
        try { h += ((string)it.Current).Length; }
        catch (InvalidOperationException) { h += 23; }
        return h;
    }

    public static int TextRangeErrors(int x)
    {
        var info = new StringInfo(x < 0 ? "" : "a\u0301");
        int h = 0;
        try { h = info.SubstringByTextElements(x, 2).Length; }
        catch (ArgumentOutOfRangeException e) { h = Hash(e.ParamName!, x); }
        try { h += StringInfo.GetTextElementEnumerator("a", x).MoveNext() ? 3 : 5; }
        catch (ArgumentOutOfRangeException e) { h = Hash(e.ParamName!, h); }
        return h;
    }

    public static int TextNullErrors(int x)
    {
        try
        {
            if (x < 0) return new StringInfo(null!).LengthInTextElements;
            if (x > 0) return StringInfo.GetTextElementEnumerator(null!).MoveNext() ? 3 : 5;
            var info = new StringInfo();
            info.String = null!;
            return 7;
        }
        catch (ArgumentNullException e) { return Hash(e.ParamName!, x); }
    }

    public static int MappingProperties(int x)
    {
        var a = new IdnMapping();
        var b = new IdnMapping();
        int h = a.Equals(b) ? 1 : 3;
        a.UseStd3AsciiRules = x < 0;
        a.AllowUnassigned = x > 0;
        h = Mix(h, a.Equals(b) ? 7 : 11);
        h = Mix(h, a.AllowUnassigned ? 17 : 19);
        h = Mix(h, a.UseStd3AsciiRules ? 23 : 29);
        return Mix(h, a.GetHashCode());
    }

    public static int MappingRoundtrip(int x)
    {
        var mapping = new IdnMapping();
        string label = x < 0 ? "BÜCHER.DE" : x > 0 ? "www.例子。测试." : "faß.e\u0301.\ud83d\udca1";
        string ascii = mapping.GetAscii(label);
        int h = Hash(ascii, x);
        h = Hash(mapping.GetUnicode(ascii), h);
        h = Hash(mapping.GetAscii("@" + label, 1), h);
        h = Hash(mapping.GetUnicode("@" + ascii, 1), h);
        h = Hash(mapping.GetAscii("@" + label + "!", 1, label.Length), h);
        return Hash(mapping.GetUnicode("@" + ascii + "!", 1, ascii.Length), h);
    }

    public static int MappingCase(int x)
    {
        var mapping = new IdnMapping();
        int h = Hash(mapping.GetAscii("ABC.Example."), x);
        h = Hash(mapping.GetUnicode("ABC.XN--BCHER-KVA.DE"), h);
        h = Hash(mapping.GetAscii("ＡＢＣ．test"), h);
        h = Hash(mapping.GetUnicode("e\u0301.fr"), h);
        h = Hash(mapping.GetAscii("a_b.test"), h);
        return Hash(mapping.GetUnicode("xn--fiq228c"), h);
    }

    public static int MappingErrors(int x)
    {
        var m = new IdnMapping { UseStd3AsciiRules = true };
        int h = 0;
        try { h = m.GetAscii(x < 0 ? "_x" : x == 0 ? "a..b" : "x-").Length; }
        catch (ArgumentException e) { h = Hash(e.ParamName!, x); }
        try { h += m.GetUnicode(x < 0 ? "xn--" : x == 0 ? "xn--abc" : "xn--z").Length; }
        catch (ArgumentException e) { h = Hash(e.ParamName!, h); }
        try { h += m.GetAscii(x == 0 ? null! : "abc", x, 4).Length; }
        catch (ArgumentException e) { h = Hash(e.ParamName!, h); }
        return h;
    }

    public static int MappingBoundaries(int x)
    {
        var map = new IdnMapping();
        var label = new string('a', x < 0 ? 63 : 64);
        int h = Hash(map.GetUnicode(label), x);
        try { h = Hash(map.GetAscii(label), h); }
        catch (ArgumentException e) { h = Hash(e.ParamName!, h); }
        try { h = Hash(map.GetUnicode(x == 0 ? "xn--a-ecp" : "a\u200db"), h); }
        catch (ArgumentException e) { h = Hash(e.ParamName!, h); }
        return Hash(map.GetAscii("I\u0307.fr"), h);
    }

    public static int MappingScripts(int x)
    {
        var map = new IdnMapping { UseStd3AsciiRules = x < 0 };
        string text = x == 0 ? "例え.テスト" : x < 0 ? "пример.рф" : "한국.테스트";
        string ascii = map.GetAscii(text);
        return Hash(map.GetUnicode(ascii), Hash(ascii, x));
    }

    public static int TextIteratorSlice(int x)
    {
        const string s = "X\ud83d\udca1a\u0301\ud83c\udde6\ud83c\udde7";
        int h = 0;
        for (int i = 0; i <= s.Length; ++i)
        {
            var it = StringInfo.GetTextElementEnumerator(s, i);
            while (it.MoveNext())
            {
                h = Mix(h, it.ElementIndex);
                h = Hash(it.GetTextElement(), h);
            }
        }
        return Mix(h, x);
    }
}
