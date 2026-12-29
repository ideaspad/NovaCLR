using System;
using System.Drawing;

public static class Color25Cases
{
    private static int Mix(int x, Color c)
    {
        x = unchecked(x * 31 + c.ToArgb());
        x = unchecked(x * 31 + (int)c.ToKnownColor());
        x = unchecked(x * 31 + c.Name.Length);
        return c.IsSystemColor ? x ^ 123 : x;
    }

    public static int Argb(int x)
    {
        Color color = Color.FromArgb(x);
        return (color.A << 24) | (color.R << 16) | (color.G << 8) | color.B;
    }

    public static int Channels(int x)
    {
        int y = x & 255;
        var c = Color.FromArgb(255 - y, 21, 99);
        var d = Color.FromArgb(y, c);
        return d.ToArgb() + (Color.FromArgb(y, 255 - y, 21, 99) == d ? 1 : 0);
    }

    public static int InvalidChannel(int x)
    {
        try { return Color.FromArgb(x, 0, 1, 2).ToArgb(); }
        catch (ArgumentException) { return x + 99; }
    }

    public static int Identity(int x)
    {
        Color c = default;
        Color clear = Color.FromArgb(0);
        var named = Color.FromName("aQuA");
        if (!c.IsEmpty || c == clear || clear.IsNamedColor) return x;
        if (named != Color.Aqua || !named.IsKnownColor || !named.IsNamedColor) return x + 1;
        if (named.Equals(Color.Cyan) || Color.FromArgb(named.ToArgb()) == named) return x + 2;
        return x + 3;
    }

    public static int Unknown(int x)
    {
        Color color = Color.FromName(x < 0 ? "my-blue" : "Blue");
        if (!color.IsNamedColor || color.IsEmpty) return 61;
        return color.IsKnownColor ? color.ToArgb() : color.Name == "my-blue" ? x + 13 : x;
    }

    public static int Known(int x)
    {
        return Mix(x, Color.FromKnownColor((KnownColor)x));
    }

    public static int EmptyField(int x)
    {
        var empty = Color.Empty;
        return Color.Empty.IsEmpty && empty == default && !empty.IsKnownColor ? x + 10 : x;
    }

    public static int Text(int x)
    {
        var c = x < 0 ? Color.Red : Color.FromArgb(x);
        return c.ToString().Length + c.Name.Length;
    }

    public static int NullName(int x)
    {
        try { return Color.FromName(null).ToArgb(); }
        catch (ArgumentNullException) { return x + 6; }
    }

    public static int Hsl(int x)
    {
        Color color = Color.FromArgb(253, x & 255, 171);
        return (int)color.GetHue() + (int)(color.GetSaturation() * 1000)
             + (int)(color.GetBrightness() * 1000);
    }

    public static int Named00(int x)
    {
        x = Mix(x, SystemColors.ActiveBorder);
        x = Mix(x, SystemColors.ActiveCaption);
        x = Mix(x, SystemColors.ActiveCaptionText);
        x = Mix(x, SystemColors.AppWorkspace);
        x = Mix(x, SystemColors.Control);
        x = Mix(x, SystemColors.ControlDark);
        x = Mix(x, SystemColors.ControlDarkDark);
        x = Mix(x, SystemColors.ControlLight);
        x = Mix(x, SystemColors.ControlLightLight);
        x = Mix(x, SystemColors.ControlText);
        return x;
    }

    public static int Named01(int x)
    {
        x = Mix(x, SystemColors.Desktop);
        x = Mix(x, SystemColors.GrayText);
        x = Mix(x, SystemColors.Highlight);
        x = Mix(x, SystemColors.HighlightText);
        x = Mix(x, SystemColors.HotTrack);
        x = Mix(x, SystemColors.InactiveBorder);
        x = Mix(x, SystemColors.InactiveCaption);
        x = Mix(x, SystemColors.InactiveCaptionText);
        x = Mix(x, SystemColors.Info);
        x = Mix(x, SystemColors.InfoText);
        return x;
    }

    public static int Named02(int x)
    {
        x = Mix(x, SystemColors.Menu);
        x = Mix(x, SystemColors.MenuText);
        x = Mix(x, SystemColors.ScrollBar);
        x = Mix(x, SystemColors.Window);
        x = Mix(x, SystemColors.WindowFrame);
        x = Mix(x, SystemColors.WindowText);
        x = Mix(x, Color.Transparent);
        x = Mix(x, Color.AliceBlue);
        x = Mix(x, Color.AntiqueWhite);
        x = Mix(x, Color.Aqua);
        return x;
    }

    public static int Named03(int x)
    {
        x = Mix(x, Color.Aquamarine);
        x = Mix(x, Color.Azure);
        x = Mix(x, Color.Beige);
        x = Mix(x, Color.Bisque);
        x = Mix(x, Color.Black);
        x = Mix(x, Color.BlanchedAlmond);
        x = Mix(x, Color.Blue);
        x = Mix(x, Color.BlueViolet);
        x = Mix(x, Color.Brown);
        x = Mix(x, Color.BurlyWood);
        return x;
    }

    public static int Named04(int x)
    {
        x = Mix(x, Color.CadetBlue);
        x = Mix(x, Color.Chartreuse);
        x = Mix(x, Color.Chocolate);
        x = Mix(x, Color.Coral);
        x = Mix(x, Color.CornflowerBlue);
        x = Mix(x, Color.Cornsilk);
        x = Mix(x, Color.Crimson);
        x = Mix(x, Color.Cyan);
        x = Mix(x, Color.DarkBlue);
        x = Mix(x, Color.DarkCyan);
        return x;
    }

    public static int Named05(int x)
    {
        x = Mix(x, Color.DarkGoldenrod);
        x = Mix(x, Color.DarkGray);
        x = Mix(x, Color.DarkGreen);
        x = Mix(x, Color.DarkKhaki);
        x = Mix(x, Color.DarkMagenta);
        x = Mix(x, Color.DarkOliveGreen);
        x = Mix(x, Color.DarkOrange);
        x = Mix(x, Color.DarkOrchid);
        x = Mix(x, Color.DarkRed);
        x = Mix(x, Color.DarkSalmon);
        return x;
    }

    public static int Named06(int x)
    {
        x = Mix(x, Color.DarkSeaGreen);
        x = Mix(x, Color.DarkSlateBlue);
        x = Mix(x, Color.DarkSlateGray);
        x = Mix(x, Color.DarkTurquoise);
        x = Mix(x, Color.DarkViolet);
        x = Mix(x, Color.DeepPink);
        x = Mix(x, Color.DeepSkyBlue);
        x = Mix(x, Color.DimGray);
        x = Mix(x, Color.DodgerBlue);
        x = Mix(x, Color.Firebrick);
        return x;
    }

    public static int Named07(int x)
    {
        x = Mix(x, Color.FloralWhite);
        x = Mix(x, Color.ForestGreen);
        x = Mix(x, Color.Fuchsia);
        x = Mix(x, Color.Gainsboro);
        x = Mix(x, Color.GhostWhite);
        x = Mix(x, Color.Gold);
        x = Mix(x, Color.Goldenrod);
        x = Mix(x, Color.Gray);
        x = Mix(x, Color.Green);
        x = Mix(x, Color.GreenYellow);
        return x;
    }

    public static int Named08(int x)
    {
        x = Mix(x, Color.Honeydew);
        x = Mix(x, Color.HotPink);
        x = Mix(x, Color.IndianRed);
        x = Mix(x, Color.Indigo);
        x = Mix(x, Color.Ivory);
        x = Mix(x, Color.Khaki);
        x = Mix(x, Color.Lavender);
        x = Mix(x, Color.LavenderBlush);
        x = Mix(x, Color.LawnGreen);
        x = Mix(x, Color.LemonChiffon);
        return x;
    }

    public static int Named09(int x)
    {
        x = Mix(x, Color.LightBlue);
        x = Mix(x, Color.LightCoral);
        x = Mix(x, Color.LightCyan);
        x = Mix(x, Color.LightGoldenrodYellow);
        x = Mix(x, Color.LightGray);
        x = Mix(x, Color.LightGreen);
        x = Mix(x, Color.LightPink);
        x = Mix(x, Color.LightSalmon);
        x = Mix(x, Color.LightSeaGreen);
        x = Mix(x, Color.LightSkyBlue);
        return x;
    }

    public static int Named10(int x)
    {
        x = Mix(x, Color.LightSlateGray);
        x = Mix(x, Color.LightSteelBlue);
        x = Mix(x, Color.LightYellow);
        x = Mix(x, Color.Lime);
        x = Mix(x, Color.LimeGreen);
        x = Mix(x, Color.Linen);
        x = Mix(x, Color.Magenta);
        x = Mix(x, Color.Maroon);
        x = Mix(x, Color.MediumAquamarine);
        x = Mix(x, Color.MediumBlue);
        return x;
    }

    public static int Named11(int x)
    {
        x = Mix(x, Color.MediumOrchid);
        x = Mix(x, Color.MediumPurple);
        x = Mix(x, Color.MediumSeaGreen);
        x = Mix(x, Color.MediumSlateBlue);
        x = Mix(x, Color.MediumSpringGreen);
        x = Mix(x, Color.MediumTurquoise);
        x = Mix(x, Color.MediumVioletRed);
        x = Mix(x, Color.MidnightBlue);
        x = Mix(x, Color.MintCream);
        x = Mix(x, Color.MistyRose);
        return x;
    }

    public static int Named12(int x)
    {
        x = Mix(x, Color.Moccasin);
        x = Mix(x, Color.NavajoWhite);
        x = Mix(x, Color.Navy);
        x = Mix(x, Color.OldLace);
        x = Mix(x, Color.Olive);
        x = Mix(x, Color.OliveDrab);
        x = Mix(x, Color.Orange);
        x = Mix(x, Color.OrangeRed);
        x = Mix(x, Color.Orchid);
        x = Mix(x, Color.PaleGoldenrod);
        return x;
    }

    public static int Named13(int x)
    {
        x = Mix(x, Color.PaleGreen);
        x = Mix(x, Color.PaleTurquoise);
        x = Mix(x, Color.PaleVioletRed);
        x = Mix(x, Color.PapayaWhip);
        x = Mix(x, Color.PeachPuff);
        x = Mix(x, Color.Peru);
        x = Mix(x, Color.Pink);
        x = Mix(x, Color.Plum);
        x = Mix(x, Color.PowderBlue);
        x = Mix(x, Color.Purple);
        return x;
    }

    public static int Named14(int x)
    {
        x = Mix(x, Color.Red);
        x = Mix(x, Color.RosyBrown);
        x = Mix(x, Color.RoyalBlue);
        x = Mix(x, Color.SaddleBrown);
        x = Mix(x, Color.Salmon);
        x = Mix(x, Color.SandyBrown);
        x = Mix(x, Color.SeaGreen);
        x = Mix(x, Color.SeaShell);
        x = Mix(x, Color.Sienna);
        x = Mix(x, Color.Silver);
        return x;
    }

    public static int Named15(int x)
    {
        x = Mix(x, Color.SkyBlue);
        x = Mix(x, Color.SlateBlue);
        x = Mix(x, Color.SlateGray);
        x = Mix(x, Color.Snow);
        x = Mix(x, Color.SpringGreen);
        x = Mix(x, Color.SteelBlue);
        x = Mix(x, Color.Tan);
        x = Mix(x, Color.Teal);
        x = Mix(x, Color.Thistle);
        x = Mix(x, Color.Tomato);
        return x;
    }

    public static int Named16(int x)
    {
        x = Mix(x, Color.Turquoise);
        x = Mix(x, Color.Violet);
        x = Mix(x, Color.Wheat);
        x = Mix(x, Color.White);
        x = Mix(x, Color.WhiteSmoke);
        x = Mix(x, Color.Yellow);
        x = Mix(x, Color.YellowGreen);
        x = Mix(x, SystemColors.ButtonFace);
        x = Mix(x, SystemColors.ButtonHighlight);
        x = Mix(x, SystemColors.ButtonShadow);
        return x;
    }

    public static int Named17(int x)
    {
        x = Mix(x, SystemColors.GradientActiveCaption);
        x = Mix(x, SystemColors.GradientInactiveCaption);
        x = Mix(x, SystemColors.MenuBar);
        x = Mix(x, SystemColors.MenuHighlight);
        x = Mix(x, Color.RebeccaPurple);
        return x;
    }
}
