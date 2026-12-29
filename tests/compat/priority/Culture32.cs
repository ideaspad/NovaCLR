using System;
using System.Globalization;
using System.Text;

public static class Culture32Cases
{
    public static int DefaultWrites(int x)
    {
        // Leave both process defaults unchanged for subsequent reference calls.
        var before = CultureInfo.DefaultThreadCurrentCulture;
        var beforeUi = CultureInfo.DefaultThreadCurrentUICulture;
        var c = new CultureInfo(127);
        try
        {
            CultureInfo.DefaultThreadCurrentCulture = c;
            CultureInfo.DefaultThreadCurrentUICulture = CultureInfo.InvariantCulture;
            return (CultureInfo.DefaultThreadCurrentCulture == c ? 1 : 0)
                + (CultureInfo.DefaultThreadCurrentUICulture!.IsReadOnly ? 2 : 0) + x;
        }
        finally
        {
            CultureInfo.DefaultThreadCurrentCulture = before;
            CultureInfo.DefaultThreadCurrentUICulture = beforeUi;
        }
    }

    public static int NumberArrays(int x)
    {
        var n = new NumberFormatInfo();
        var input = new int[3];
        input[0] = 3;
        input[1] = (x & 1) + 2;
        n.CurrencyGroupSizes = input;
        input[0] = 4;
        n.NumberGroupSizes = input;
        n.PercentGroupSizes = new int[0];
        var copy = NumberFormatInfo.ReadOnly(n);
        var output = n.NumberGroupSizes;
        output[0] = 9;
        n.NumberGroupSizes = new int[] { 5 };
        return n.CurrencyGroupSizes[0] * 11 + n.CurrencyGroupSizes[1]
            + n.NumberGroupSizes[0] + n.PercentGroupSizes.Length
            + copy.NumberGroupSizes[0] * 7 + copy.NumberGroupSizes[2];
    }

    public static int Digits(int x)
    {
        var n = new NumberFormatInfo();
        var digits = n.NativeDigits;
        digits[0] = "\u0660";
        digits[8] = "\uE000";
        digits[9] = "\U0001D7D7";
        n.NativeDigits = digits;
        var copy = n.NativeDigits;
        copy[8] = "8";
        digits[0] = "changed";
        return n.NativeDigits[8][0] + n.NativeDigits[0].Length + copy[0][0] + n.NativeDigits[9].Length + x;
    }

    public static int ArrayErrors(int x)
    {
        var n = new NumberFormatInfo();
        int result = 0;
        try { n.NumberGroupSizes = new int[] { 0, 1 }; }
        catch (ArgumentException e) { if (e.ParamName == "value") result += 1; }
        try { n.NativeDigits = null!; }
        catch (ArgumentNullException e) { if (e.ParamName == "nativeDig") result += 2; }
        try { n.NativeDigits = new string[10]; }
        catch (ArgumentNullException e) { if (e.ParamName == "value") result += 4; }
        try { NumberFormatInfo.InvariantInfo.NumberDecimalDigits = -1; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") result += 8; }
        try { NumberFormatInfo.InvariantInfo.CurrencySymbol = null!; }
        catch (ArgumentNullException e) { if (e.ParamName == "value") result += 16; }
        return result + n.NumberGroupSizes[0] + x;
    }

    public static int CultureCopies(int x)
    {
        var name = new CultureInfo("");
        var id = new CultureInfo(127);
        var named = new CultureInfo("", (x & 1) == 0);
        var numeric = new CultureInfo(127, (x & 1) != 0);
        var specific = CultureInfo.CreateSpecificCulture("");
        var copy = CultureInfo.ReadOnly(name);
        return name.LCID + id.Name.Length + (numeric.UseUserOverride ? 1 : 0)
            + (named.IsReadOnly ? 2 : 0) + (specific.IsReadOnly ? 4 : 0)
            + (name == named ? 8 : 0) + (copy.IsReadOnly ? 16 : 0) + (id == numeric ? 32 : 0)
            + (copy == CultureInfo.ReadOnly(copy) ? 64 : 0) + (copy == name ? 128 : 0)
            + (numeric.Parent == CultureInfo.InvariantCulture ? 256 : 0);
    }

    public static int Defaults(int x)
    {
        var f = CultureInfo.InvariantCulture.GetConsoleFallbackUICulture();
        return x + (f.IsReadOnly ? 2 : 0) + f.Name.Length
            + (CultureInfo.DefaultThreadCurrentCulture == null ? 4 : 0)
            + (CultureInfo.DefaultThreadCurrentUICulture == null ? 8 : 0);
    }

    public static int ReadOnlyInfo(int x)
    {
        var c = new CultureInfo(127);
        c.TextInfo.ListSeparator = ";!";
        var numbers = c.NumberFormat;
        numbers.CurrencySymbol = "XX";
        numbers.NumberDecimalDigits = x & 1;
        var copy = CultureInfo.ReadOnly(c);
        var text = TextInfo.ReadOnly(c.TextInfo);
        var frozen = NumberFormatInfo.ReadOnly(numbers);
        c.TextInfo.ListSeparator = ":";
        numbers.CurrencySymbol = "Z";
        numbers.NumberDecimalDigits = 7;
        return copy.NumberFormat.CurrencySymbol.Length + copy.NumberFormat.NumberDecimalDigits
            + frozen.CurrencySymbol.Length * 7 + frozen.NumberDecimalDigits * 3
            + c.TextInfo.ListSeparator.Length * 5 + text.ListSeparator.Length
            + copy.TextInfo.ListSeparator.Length * 31 + numbers.NumberDecimalDigits
            + (c.TextInfo.IsReadOnly ? 256 : 0) + (frozen.IsReadOnly ? 512 : 0)
            + (copy.TextInfo.IsReadOnly ? 1024 : 0);
    }

    public static int NumberSettings(int x)
    {
        var n = new NumberFormatInfo();
        n.NumberDecimalSeparator = "n";
        n.CurrencyDecimalSeparator = "c";
        n.PercentDecimalSeparator = "p";
        n.NumberGroupSeparator = "!";
        n.CurrencyGroupSeparator = "$";
        n.PercentGroupSeparator = "%";
        n.NaNSymbol = "custom";
        n.CurrencyDecimalDigits = x & 15;
        n.PercentDecimalDigits = 99;
        n.CurrencyNegativePattern = 16;
        n.PercentNegativePattern = 11;
        n.DigitSubstitution = DigitShapes.NativeNational;
        return (n.IsReadOnly ? 1024 : 0) + n.NumberDecimalSeparator[0]
            + n.CurrencyDecimalSeparator[0] + n.PercentDecimalSeparator[0]
            + n.NumberGroupSeparator[0] + n.CurrencyGroupSeparator[0]
            + n.PercentGroupSeparator[0] + n.NaNSymbol.Length
            + n.CurrencyDecimalDigits + n.NumberDecimalDigits + n.PercentDecimalDigits
            + n.CurrencyNegativePattern + n.PercentNegativePattern + (int)n.DigitSubstitution
            + (NumberFormatInfo.GetInstance(n) == n ? 2048 : 0);
    }

    public static int NumberErrors(int x)
    {
        var f = new NumberFormatInfo();
        int result = 0;
        try { f.NumberDecimalDigits = -1; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") result += 1; }
        try { f.NegativeSign = null!; }
        catch (ArgumentNullException e) { if (e.ParamName == "value") result += 2; }
        try { f.CurrencyDecimalSeparator = ""; }
        catch (ArgumentException e) { if (e.ParamName == "value") result += 4; }
        try { NumberFormatInfo.InvariantInfo.PercentSymbol = "q"; }
        catch (InvalidOperationException) { result += 8; }
        try { CultureInfo.InvariantCulture.TextInfo.ListSeparator = "|"; }
        catch (InvalidOperationException) { result += 16; }
        return result + f.NumberDecimalDigits + f.CurrencyDecimalSeparator[0] + x;
    }

    public static int CultureErrors(int x)
    {
        int result = 0;
        try { _ = new CultureInfo(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "culture") result += 1; }
        try { _ = new CultureInfo(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") result += 2; }
        try { _ = CultureInfo.GetCultureInfo("", null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "altName") result += 4; }
        try { _ = CompareInfo.GetCompareInfo(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "culture") result += 8; }
        try { _ = CultureInfo.CreateSpecificCulture(null!); }
        catch (NullReferenceException) { result += 16; }
        return result ^ x;
    }

    public static int Sortable(int x)
    {
        string text = (x & 1) == 0 ? "\u0000\u00ad\u0301\U0001F600" : "ok\uE000";
        var rune = new Rune((x & 1) == 0 ? 0x10428 : 0x10FFFF);
        return (CompareInfo.IsSortable(text) ? 1 : 0)
            + (CompareInfo.IsSortable(text.AsSpan(1)) ? 2 : 0)
            + (CompareInfo.IsSortable('\uD800') ? 4 : 0)
            + (CompareInfo.IsSortable('\u0378') ? 8 : 0)
            + (CompareInfo.IsSortable('\u0301') ? 16 : 0)
            + (CompareInfo.IsSortable(rune) ? 32 : 0)
            + (CompareInfo.IsSortable("") ? 64 : 0)
            + (CompareInfo.IsSortable("\U000F0000") ? 128 : 0);
    }

    public static int Title(int x)
    {
        var t = CultureInfo.InvariantCulture.TextInfo;
        var s = t.ToTitleCase((x & 1) == 0 ? "hi NASA xYz O'NEILL D'ABC word+more foo_bar"
            : "ǆungla ǉubǉana i’m a\u0301BCD \U00010428\U00010400 next ßeta");
        int hash = 0;
        for (int i = 0; i < s.Length; ++i) hash = hash * 31 + s[i];
        return hash;
    }

    public static int NullText(int x)
    {
        int result = 0;
        try { CompareInfo.IsSortable(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "text") result += 1; }
        try { CultureInfo.InvariantCulture.TextInfo.ToTitleCase(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "str") result += 2; }
        return x ^ result;
    }

    public static int Display(int x)
    {
        var c = CultureInfo.InvariantCulture;
        return x + c.ToString().Length + c.TextInfo.ToString().Length * 11 + c.CompareInfo.ToString().Length;
    }
}
