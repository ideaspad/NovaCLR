#nullable disable

public static class StringCases
{
    private static string Input(int x)
    {
        if (x == 0) return "";
        if (x == 1) return "A\0B";
        if (x == -1) return "\uD83D\uDE80";
        if (x < 0) return "\uD83D\uFFFF";
        return " \r\nA\u2028B ";
    }

    private static int Hash(string value)
    {
        int hash = value.Length;
        for (int i = 0; i < value.Length; ++i) hash = unchecked(hash * 31 + value[i]);
        return hash;
    }

    public static int Repeated(int x) => Hash(new string((char)x, x & 7));

    public static int RepeatFault(int x)
    {
        try { return new string((char)x, x | int.MinValue).Length; }
        catch (System.ArgumentOutOfRangeException) { return 97; }
    }

    public static int CloneIdentity(int x)
    {
        string value = Input(x);
        return (object)value == value.Clone() ? value.Length + 1 : -1;
    }

#pragma warning disable CS0618 // Probe the obsolete but still public String.Copy API.
    public static int CopyIdentity(int x)
    {
        string value = Input(x);
        string copy = string.Copy(value);
        return copy == value && (object)copy != (object)value ? Hash(copy) : -1;
    }

    public static int CopyFault(int x)
    {
        try { return string.Copy(x == 1 ? null : Input(x)).Length; }
        catch (System.ArgumentNullException) { return 101; }
    }
#pragma warning restore CS0618

    public static int Code(int x) => (int)Input(x).GetTypeCode();

    public static int InvalidComparison(int x)
    {
        System.StringComparison mode = (System.StringComparison)(x < 0 ? x : x | 6);
        string text = Input(x);
        int checks = 0;
        try { checks += text.IndexOf('X', mode); }
        catch (System.ArgumentException) { checks += 1; }
        try { checks += text.Replace(x == 0 ? null : "a", "b", mode).Length; }
        catch (System.ArgumentNullException) { return -2; }
        catch (System.ArgumentException) { checks += 2; }
        try { checks += text.IndexOf((string)null, mode); }
        catch (System.ArgumentNullException) { checks += 4; }
        try { checks += string.Compare(text, null, mode); }
        catch (System.ArgumentException) { checks += 8; }
        try { checks += string.Equals(text, text, mode) ? 1 : 0; }
        catch (System.ArgumentException) { checks += 16; }
        return checks;
    }

    private const System.StringComparison Fold = System.StringComparison.OrdinalIgnoreCase;

    private static string FoldSource(int x)
    {
        if (x == 0) return "aaAaA";
        if (x == 1) return "\u017F\u0131\u0130sSi";
        if (x == -1) return "\u03C2\u03A3\u03C3";
        if (x < 0) return "\U00010428\U00010400\U00010428";
        return "\uD801\uDC28b\uDC28B";
    }

    private static string FoldTarget(int x)
    {
        if (x == 0) return "AA";
        if (x == 1) return "S";
        if (x == -1) return "\u03C3";
        if (x < 0) return "\U00010400";
        return "\uDC28B";
    }

    public static int FoldCompare(int x)
    {
        string a = FoldSource(x);
        string b = FoldTarget(x);
        return unchecked(string.Compare(a, b, Fold) * 131
            + string.Compare(a, 0, b, 0, b.Length, Fold));
    }

    public static int FoldEqual(int x)
    {
        string a = FoldSource(x);
        string b = FoldTarget(x);
        return (a.StartsWith(b, Fold) ? 1 : 0) | (a.EndsWith(b, Fold) ? 2 : 0)
             | (a.Equals(a.ToUpperInvariant(), Fold) ? 4 : 0)
             | (string.Equals(a, a.ToLowerInvariant(), Fold) ? 8 : 0)
             | (a.Contains(b, Fold) ? 16 : 0) | (a.Contains(b[0], Fold) ? 32 : 0);
    }

    public static int FoldSearch(int x)
    {
        string a = FoldSource(x);
        string b = FoldTarget(x);
        int end = a.Length - 1;
        int hash = a.IndexOf(b[0], Fold);
        hash = hash * 11 + a.IndexOf(b, Fold);
        hash = hash * 11 + a.IndexOf(b, 1, Fold);
        hash = hash * 11 + a.IndexOf(b, 1, end, Fold);
        hash = hash * 11 + a.LastIndexOf(b, Fold);
        hash = hash * 11 + a.LastIndexOf(b, end - 1, Fold);
        return hash * 11 + a.LastIndexOf(b, end - 1, end, Fold);
    }

    public static int FoldReplace(int x)
    {
        string a = FoldSource(x);
        string b = FoldTarget(x);
        return Hash(a.Replace(b, x == 0 ? null : "++", Fold));
    }

    private static string CaseInput(int x)
    {
        if (x == 0) return "";
        if (x == 1) return "already lower\0";
        if (x == -1) return "UPPER";
        if (x < 0) return "iI\u0130\u0131\u00DF\u1E9E\u03A3\u03C2";
        return "\uDC00\U00010400\U00010428\uD800\U0001E921\U0001E943";
    }

    public static int UpperInvariant(int x)
    {
        string source = CaseInput(x);
        string result = source.ToUpperInvariant();
        return Hash(result) ^ ((object)source == (object)result ? 1 : 0);
    }

    public static int LowerInvariant(int x)
    {
        string source = CaseInput(x);
        string result = source.ToLowerInvariant();
        return Hash(result) ^ ((object)source == (object)result ? 1 : 0);
    }

    public static int InvariantIdentity(int x)
    {
        string source = Input(x);
        return ((object)source == (object)source.ToUpperInvariant() ? 1 : 0)
             | ((object)source == (object)source.ToLowerInvariant() ? 2 : 0);
    }

    public static int Interned(int x)
    {
        string first = string.Intern(string.Concat(Input(x), "-suffix"));
        string next = string.Concat(Input(x), "-suffix");
        return (object)first == (object)string.IsInterned(next) &&
               (object)first == (object)string.Intern(next) ? Hash(next) : -1;
    }

    public static int InternFault(int x)
    {
        try { return string.Intern(x == 0 ? null : Input(x)).Length; }
        catch (System.ArgumentNullException) { return 103; }
    }

    public static int CharOrdinal(int x) =>
        Input(x).IndexOf((char)(x == 1 ? 0 : x == -1 ? 0xDE80 : x), System.StringComparison.Ordinal);

    public static int ReplaceOrdinal(int x) =>
        Hash("ABABABA".Replace("ABA", x == 0 ? null : Input(x), System.StringComparison.Ordinal));

    public static int ReplaceFault(int x)
    {
        try { return Input(x).Replace("", "X", System.StringComparison.Ordinal).Length; }
        catch (System.ArgumentException) { return 107; }
    }

    private static string Lines(int x) =>
        string.Concat(Input(x), "\r\n\r\nA\nB\rC\fD\u0085E\u2028F\u2029G\vH");

    public static int PlatformLines(int x) => Hash(Lines(x).ReplaceLineEndings());
    public static int CustomLines(int x) => Hash(Lines(x).ReplaceLineEndings(Input(x)));
    public static int LinesFault(int x)
    {
        try { return Input(x).ReplaceLineEndings(null).Length; }
        catch (System.ArgumentNullException) { return 113; }
    }

    public static int ProviderText(int x)
    {
        string value = Input(x);
        return (object)value.ToString((System.IFormatProvider)null) == (object)value ? Hash(value) : -1;
    }

    public static int ObjectOne(int x) => Hash(string.Concat((object)Input(x)));
    public static int ObjectTwo(int x) => Hash(string.Concat((object)Input(x), (object)"tail"));
    public static int ObjectThree(int x) =>
        Hash(string.Concat((object)"head", (object)Input(x), (object)(x == 0 ? null : "tail")));

    public static int FormatOne(int x) => Hash(string.Format("{{{0,4}}}", (object)Input(x)));
    public static int FormatTwo(int x) =>
        Hash(string.Format("{1,-3}|{0}|{1}", (object)Input(x), (object)"Q"));
    public static int FormatThree(int x) =>
        Hash(string.Format("{2:X}:{0}:{1}", (object)"Q", (object)null, (object)Input(x)));
    public static int ProviderOne(int x) =>
        Hash(string.Format((System.IFormatProvider)null, "<{0}>", (object)Input(x)));
    public static int ProviderTwo(int x) =>
        Hash(string.Format((System.IFormatProvider)null, "{1, 6}{0}", (object)null, (object)Input(x)));
    public static int ProviderThree(int x) =>
        Hash(string.Format((System.IFormatProvider)null, "{0}{1}{2}", (object)"[", (object)Input(x), (object)"]"));

    public static int BadFormat(int x)
    {
        string format = x == 0 ? "{0" : x == 1 ? "{2}" : x < 0 ? "}" : "{0,+1}";
        try { return string.Format(format, (object)Input(x)).Length; }
        catch (System.FormatException) { return 109; }
    }
}
