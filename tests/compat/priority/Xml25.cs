using System;
using System.Xml;
using System.Xml.Serialization;

public static class Xml25Cases
{
    private static int Hash(string s)
    {
        if (s == null) return -1;
        int h = 17;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    public static int NameOrToken(int x)
    {
        string s = x == 0 ? "" : x == -1 ? "1:abc" : x == 1 ? ":a::b" :
            x < 0 ? "\u0300A" : "\u4E00_\u0300";
        return (XmlReader.IsName(s) ? 1 : 0) | (XmlReader.IsNameToken(s) ? 2 : 0);
    }

    public static int InvalidNames(int x)
    {
        string s = x == 0 ? " " : x < 0 ? "a\u0000b" : "x\U0001F600";
        return (XmlReader.IsName(s) ? 1 : 2) + (XmlReader.IsNameToken(s) ? 4 : 8);
    }

    public static int NullName(int x)
    {
        try { return (x < 0 ? XmlReader.IsName(null!) : XmlReader.IsNameToken(null!)) ? 1 : 0; }
        catch (ArgumentNullException) { return x ^ 67; }
    }

    public static int Qualified(int x)
    {
        string name = x == 0 ? null! : x < 0 ? "a:b" : "hello";
        string ns = x == -1 ? null! : x == 1 ? "" : "urn:example";
        return Hash(XmlQualifiedName.ToString(name, ns)) ^ Hash(XmlQualifiedName.ToString(null!, null!));
    }

    public static int Identifiers(int x)
    {
        string s = x == 0 ? "1-A!b" : x == 1 ? "A-B" : x == -1 ? "\u01C5ab" :
            x < 0 ? "\u0300a\u16EE\u0488" : "\U0001F600";
        return Hash(CodeIdentifier.MakeValid(s)) + Hash(CodeIdentifier.MakeCamel(s)) * 17 +
            Hash(CodeIdentifier.MakePascal(s)) * 31;
    }

    public static int IdentifierLimit(int x)
    {
        string s = (x < 0 ? "1" : "___") + new string('z', x == 0 ? 500 : 520);
        return Hash(CodeIdentifier.MakeValid(s)) ^ CodeIdentifier.MakePascal(s).Length;
    }

    public static int NullIdentifier(int x)
    {
        try { return Hash(x < 0 ? CodeIdentifier.MakeCamel(null!) : x > 0 ?
            CodeIdentifier.MakePascal(null!) : CodeIdentifier.MakeValid(null!)); }
        catch (ArgumentNullException) { return x ^ 81; }
    }

    public static int GuidRoundTrip(int x)
    {
        string s = x == 0 ? "00000000000000000000000000000000" :
            x < 0 ? "{DEADBEEF-1234-5678-90AB-000011112222}" : "  01234567-89AB-CDEF-ABCD-0123456789AB ";
        Guid g = XmlConvert.ToGuid(s);
        return Hash(XmlConvert.ToString(g)) ^ g.GetHashCode();
    }

    public static int GuidInvalid(int x)
    {
        string s = x == 0 ? null! : x < 0 ? "no-guid" :
            "{0x100000000,0x0000,0x0000,{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}}";
        try { return Hash(XmlConvert.ToString(XmlConvert.ToGuid(s))); }
        catch (ArgumentNullException) { return x ^ 41; }
        catch (OverflowException) { return x ^ 42; }
        catch (FormatException) { return x ^ 43; }
    }
}
