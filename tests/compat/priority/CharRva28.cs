using System.IO;

public static class CharRva28Cases
{
    public static int ArrayWrites(int x)
    {
        var writer = new StringWriter();
        writer.NewLine = ":";
        var chars = new[] { 'x', 'y', 'z' };
        writer.Write(chars);
        writer.Write(chars, x & 1, 2);
        writer.WriteLine(chars);
        writer.WriteLine(chars, 1, 2);
        string s = writer.ToString();
        return s[3] + 7 * s.Length + s[9];
    }

    public static int Utf16Units(int x)
    {
        var chars = new[] { '\0', '\u00e9', '\u6c34', '\ud83c', '\udf0a' };
        foreach (char c in chars) x = unchecked(x * 31 + c);
        return x;
    }

    public static int IndependentCopies(int x)
    {
        var a = new[] { '\uffff', '\u1234', '\uabcd', '\0' };
        var b = new[] { '\uffff', '\u1234', '\uabcd', '\0' };
        a[x & 3] = (char)x;
        return unchecked(a[x & 3] + b[x & 3] * 17 + b[2]);
    }
}
