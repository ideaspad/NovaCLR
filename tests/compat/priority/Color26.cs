using System;
using System.Drawing;

public static class Color26Cases
{
    private static int Mix(int x, Color c)
    {
        x = unchecked(x * 31 + c.ToArgb());
        x = unchecked(x * 31 + (int)c.ToKnownColor());
        return unchecked(x * 31 + (c.IsEmpty ? 1 : 0));
    }

    public static int ColorRef(int x)
    {
        var c = Color.FromArgb(x);
        var win = ColorTranslator.ToWin32(c);
        var ole = ColorTranslator.ToOle(c);
        return Mix(Mix(win + ole, ColorTranslator.FromWin32(x)), ColorTranslator.FromOle(x));
    }

    public static int KnownConversions(int x)
    {
        for (int i = 1; i <= (int)KnownColor.RebeccaPurple; ++i)
        {
            var c = Color.FromKnownColor((KnownColor)i);
            int ole = ColorTranslator.ToOle(c);
            int win = ColorTranslator.ToWin32(c);
            x = Mix(Mix(x ^ win ^ ole, ColorTranslator.FromOle(ole)), ColorTranslator.FromWin32(win));
        }
        return x;
    }

    public static int SystemIndices(int x)
    {
        for (int i = 0; i < 33; ++i)
        {
            int value = int.MinValue + i;
            x = Mix(Mix(x, ColorTranslator.FromWin32(value)), ColorTranslator.FromOle(value));
        }
        return x;
    }

    public static int HtmlRgb(int x)
    {
        var c = Color.FromArgb(x);
        string text = ColorTranslator.ToHtml(c);
        if (text.Length != 7 || text[0] != '#') return 1;
        return Mix(x, ColorTranslator.FromHtml(text));
    }

    public static int HtmlShorthand(int x)
    {
        return Mix(Mix(x, ColorTranslator.FromHtml("#f00")), ColorTranslator.FromHtml("#aBc"));
    }

    public static int HtmlEmpty(int x)
    {
        if (!ColorTranslator.FromHtml(null).IsEmpty || !ColorTranslator.FromHtml("  ").IsEmpty) return 1;
        if (ColorTranslator.ToHtml(Color.Empty) != "") return 2;
        return ColorTranslator.ToHtml(Color.FromArgb(23, 0, 171, 239)) == "#00ABEF" ? x : 3;
    }

    public static int HtmlName(int x)
    {
        var c = ColorTranslator.FromHtml("'MyBlue'");
        if (c.Name != "MyBlue" || ColorTranslator.ToHtml(c) != c.Name) return 1;
        if (ColorTranslator.ToHtml(Color.LightGray) != "LightGrey") return 2;
        return Mix(Mix(x, ColorTranslator.FromHtml("LightGrey")), ColorTranslator.FromHtml(" cyan "));
    }

    public static int HtmlAliases(int x)
    {
        var a = ColorTranslator.FromHtml("BuTtOnFaCe");
        var b = ColorTranslator.FromHtml("ThreeDHighlight");
        var c = ColorTranslator.FromHtml("threedlightshadow");
        return Mix(Mix(Mix(x, a), b), c);
    }

    public static int HtmlNumbers(int x)
    {
        x = Mix(Mix(x, ColorTranslator.FromHtml("255, 0, 0")), ColorTranslator.FromHtml("4, 3, 2, 1"));
        x = Mix(Mix(x, ColorTranslator.FromHtml("0x00FFFF")), ColorTranslator.FromHtml("&HFF00FF"));
        return Mix(Mix(x, ColorTranslator.FromHtml("-1")), ColorTranslator.FromHtml("#80FF0000"));
    }

    public static int HtmlPalette(int x)
    {
        for (int i = 1; i <= (int)KnownColor.RebeccaPurple; ++i)
        {
            string name = ColorTranslator.ToHtml(Color.FromKnownColor((KnownColor)i));
            for (int j = 0; j < name.Length; ++j) x = unchecked(x * 31 + name[j]);
            x = Mix(x, ColorTranslator.FromHtml(name));
        }
        return x;
    }

    public static int HtmlDuplicates(int x)
    {
        x = Mix(x, ColorTranslator.FromHtml("0xFFF0F0F0"));
        x = Mix(x, ColorTranslator.FromHtml("0xFF0078D7"));
        return Mix(x, ColorTranslator.FromHtml("0xFF000000"));
    }

    public static int MalformedHex(int x)
    {
        try { return ColorTranslator.FromHtml(x < 0 ? "#GGG" : "#zzFF00").ToArgb(); }
        catch (FormatException) { return x ^ 35; }
    }

    public static int InvalidNameOrNumber(int x)
    {
        try { return ColorTranslator.FromHtml(x < 0 ? "not-a-color" : "1,2,256").ToArgb(); }
        catch (ArgumentException) { return x ^ 77; }
    }

#pragma warning disable SYSLIB5002
    public static int AlternatePalette(int x)
    {
        var old = SystemColors.UseAlternativeColorSet;
        var window = SystemColors.Window;
        var before = window.ToArgb();
        SystemColors.UseAlternativeColorSet = !old;
        var changed = SystemColors.UseAlternativeColorSet != old && window.ToArgb() != before;
        x = Mix(x, window);
        x = Mix(x, Color.FromArgb(12, window));
        x = Mix(x, ColorTranslator.FromWin32(ColorTranslator.ToWin32(window)));
        SystemColors.UseAlternativeColorSet = old;
        return changed && window.ToArgb() == before ? x : 1;
    }

    public static int AlternateSystems(int x)
    {
        var old = SystemColors.UseAlternativeColorSet;
        SystemColors.UseAlternativeColorSet = true;
        for (int i = 1; i <= (int)KnownColor.RebeccaPurple; ++i)
        {
            var c = Color.FromKnownColor((KnownColor)i);
            if (c.IsSystemColor) x = Mix(x ^ ColorTranslator.ToOle(c), c);
        }
        SystemColors.UseAlternativeColorSet = old;
        return x;
    }
#pragma warning restore SYSLIB5002
}
