#nullable disable
using System;
using System.Globalization;

internal sealed class DerivedFormat16 : FormattableString
{
    private readonly int value;
    internal int Calls;

    internal DerivedFormat16(int x) => value = x;
    public override string Format => "{0}";
    public override int ArgumentCount => 1;
    public override object GetArgument(int index) => index == 0 ? value : throw new IndexOutOfRangeException();
    public override object[] GetArguments() => new object[] { value };
    public override string ToString(IFormatProvider provider)
    {
        Calls++;
        return provider == null ? "null" : $"[{value:X8}]";
    }

    internal string Render() => base.ToString();
}

internal sealed class DerivedComparer16 : StringComparer
{
    private readonly int seed;
    internal DerivedComparer16(int x) => seed = x;
    public override int Compare(string left, string right) => (left.Length - right.Length) ^ seed;
    public override bool Equals(string left, string right) => left.Length == right.Length;
    public override int GetHashCode(string value) => value.Length ^ seed;
}

internal sealed class CustomFormat16 : ICustomFormatter
{
    internal int Calls;
    public string Format(string format, object arg, IFormatProvider provider)
    {
        Calls++;
        if (arg == null) return format;
        if (provider == null) return $"<{(int)arg:D6}>";
        return format + "!";
    }
}

public static class Format16Cases
{
    private static int Hash(string text)
    {
        int value = text.Length;
        for (int i = 0; i < text.Length; ++i) value = unchecked(value * 31 + text[i]);
        return value;
    }

    public static int BaseFormat(int x)
    {
        var instance = new DerivedFormat16(x);
        string first = instance.Render();
        string second = instance.Render();
        return unchecked(Hash(first) * 31 + Hash(second) + instance.Calls);
    }

    public static int BaseComparer(int x)
    {
        var comparer = new DerivedComparer16(x);
        int comparison = comparer.Compare("a", "bcd");
        int equals = comparer.Equals("a", "b") ? 1 : 0;
        return unchecked(comparison * 17 + equals + comparer.GetHashCode("1234"));
    }

    public static int Custom(int x)
    {
        var instance = new CustomFormat16();
        string a = ((ICustomFormatter)instance).Format("x", x, null);
        string b = ((ICustomFormatter)instance).Format("y", x, CultureInfo.InvariantCulture);
        string c = ((ICustomFormatter)instance).Format("z", null, null);
        return unchecked(Hash(a) + 7 * Hash(b) + 11 * Hash(c) + instance.Calls);
    }
}
