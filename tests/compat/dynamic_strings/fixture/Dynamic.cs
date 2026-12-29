public static class Dynamic
{
    private static string Pick(int id)
    {
        if (id < 0) return null;
        if (id == 0) return "";
        if (id == 1) return "A\0B";
        if (id == 2) return "A\0";
        if (id == 3) return "B";
        if (id == 4) return "\uD83D";
        if (id == 5) return "\uDE80";
        if (id == 6) return "\uD83D\uDE80";
        if (id == 8) return "AA";
        if (id == 9) return "A";
        if (id == 10) return "AAA";
        if (id == 11) return "AAAA";
        if (id == 12) return "AB";
        if (id == 13) return "A\0BC";
        if (id == 14) return "\0";
        if (id == 15) return "AAAAA";
        if (id == 16) return "\t\n\v\f\r \u0085\u00A0\u1680\u2000\u2001\u2002\u2003\u2004\u2005\u2006\u2007\u2008\u2009\u200A\u2028\u2029\u202F\u205F\u3000";
        if (id == 17) return "\u2000A\0 \u2003";
        if (id == 18) return "\u200B\uFEFF\u180E";
        if (id == 19) return "\0B\0";
        if (id == 20) return "AA\0AA";
        if (id == 21) return "\uD83DB\uD83D";
        if (id == 22) return " \uFEFF \u200B ";
        return "A\0B\uD83D\uDE80";
    }

    public static int Compare(int a, int b, int c) =>
        (string.Equals(Pick(a), Pick(b)) ? 1 : 0) |
        (Pick(a) != Pick(b) ? 2 : 0) |
        (string.IsNullOrEmpty(Pick(a)) ? 4 : 0);

    public static int Join(int a, int b, int c)
    {
        string value = string.Concat(Pick(a), Pick(b));
        return (value == Pick(c) ? 1 : 0) |
               ((object)value == (object)Pick(c) ? 2 : 0) |
               ((object)value == (object)string.Concat(Pick(a), Pick(b)) ? 4 : 0) |
               (string.IsNullOrEmpty(value) ? 8 : 0) |
               (value.Length << 4);
    }

    public static int Unit(int a, int b, int c) => string.Concat(Pick(a), Pick(b))[c];
    public static int Find(int a, int b, int c) => Pick(a).IndexOf((char)b);
    public static int FindFrom(int a, int b, int c) => Pick(a).IndexOf((char)b, c);
    public static int FindLast(int a, int b, int c) => Pick(a).LastIndexOf((char)b);
    public static int LastFrom(int a, int b, int c) => Pick(a).LastIndexOf((char)b, c);

    // The C trace has three i32 arguments. Choose the unit by fixture ID
    // so the other two arguments can independently vary start and count.
    private static int Needle(int id)
    {
        if (id == 4) return 0xD83D;
        if (id == 6) return 0xDE80;
        if (id == 11) return 'A';
        return 0;
    }

    public static int FindRange(int a, int b, int c) => Pick(a).IndexOf((char)Needle(a), b, c);
    public static int LastRange(int a, int b, int c) => Pick(a).LastIndexOf((char)Needle(a), b, c);
    public static int Tail(int a, int b, int c)
    {
        string value = Pick(a).Substring(b);
        return (string.Equals(value, Pick(c)) ? 1 : 0) |
               ((object)value == (object)Pick(c) ? 2 : 0) |
               (value.Length << 2);
    }

    public static int Slice(int a, int b, int c)
    {
        string value = Pick(a).Substring(b, c);
        return ((object)value == (object)Pick(a) ? 1 : 0) |
               ((object)value == (object)Pick(0) ? 2 : 0) |
               (value != Pick(4) ? 4 : 0) |
               (value.IndexOf('\0') + 1 << 3) |
               (value.Length << 8);
    }

    public static int Grow(int times)
    {
        string value = Pick(3);
        for (int i = 0; i < times; ++i) value = string.Concat(value, value);
        return value.Length;
    }

    private static int Fingerprint(string value, string original)
    {
        int hash = 1;
        for (int i = 0; i < value.Length; ++i) hash = unchecked(hash * 31 + value[i]);
        return (hash << 2) | ((object)value == (object)original ? 1 : 0)
                          | ((object)value == (object)Pick(0) ? 2 : 0);
    }

    public static int JoinThree(int a, int b, int c) =>
        Fingerprint(string.Concat(Pick(a), Pick(b), Pick(c)), Pick(b));
    public static int JoinFour(int a, int b, int c) =>
        Fingerprint(string.Concat(Pick(a), Pick(b), Pick(c), Pick(a)), Pick(b));
    public static int JoinFourTail(int a, int b, int c) =>
        Fingerprint(string.Concat(Pick(a), Pick(b), Pick(c), Pick(c + 1)), Pick(c + 1));
    public static int Matches(int a, int b, int c) => Pick(a).Equals(Pick(b)) ? 1 : 0;
    public static int Includes(int a, int b, int c) => Pick(a).Contains(Pick(b)) ? 1 : 0;
    public static int HasUnit(int a, int b, int c) => Pick(a).Contains((char)b) ? 1 : 0;
    public static int ReplaceText(int a, int b, int c) =>
        Fingerprint(Pick(a).Replace(Pick(b), Pick(c)), Pick(a));
    public static int ReplaceUnit(int a, int b, int c) =>
        Fingerprint(Pick(a).Replace((char)b, (char)c), Pick(a));
    public static int Display(int a, int b, int c) => Fingerprint(Pick(a).ToString(), Pick(a));
    public static int Prefix(int a, int b, int c) =>
        Pick(a).StartsWith(Pick(b), (System.StringComparison)c) ? 1 : 0;
    public static int Suffix(int a, int b, int c) =>
        Pick(a).EndsWith(Pick(b), (System.StringComparison)c) ? 1 : 0;
    public static int Ordinal(int a, int b, int c) => string.CompareOrdinal(Pick(a), Pick(b));
    public static int Ordered(int a, int b, int c) =>
        string.Compare(Pick(a), Pick(b), (System.StringComparison)c);
    public static int Search(int a, int b, int c) =>
        Pick(a).IndexOf(Pick(b), (System.StringComparison)c);
    public static int SearchFrom(int a, int b, int c) =>
        Pick(a).IndexOf(Pick(b), c, System.StringComparison.Ordinal);

    private static int Start(int mode)
    {
        if (mode == 1) return 1;
        if (mode == 2) return -1;
        if (mode == 3) return int.MaxValue;
        if (mode >= 11 && mode <= 14) return mode - 9;
        if (mode == 15 || mode == 16) return 3;
        if (mode == 17 || mode == 22) return -1;
        if (mode == 18) return int.MinValue;
        if (mode == 20) return 4;
        if (mode == 21) return 2;
        return 0;
    }

    private static int Count(int mode)
    {
        if (mode == 4) return -1;
        if (mode == 5) return int.MaxValue;
        if (mode == 6) return 0;
        if (mode == 7) return 3;
        if (mode >= 11 && mode <= 14) return mode - 8;
        if (mode == 15 || mode == 20 || mode == 21) return 0;
        if (mode == 16) return 3;
        if (mode == 17) return -1;
        if (mode == 19) return int.MinValue;
        if (mode == 22) return 5;
        return 1;
    }

    public static int OrdinalPart(int a, int b, int c) =>
        string.CompareOrdinal(Pick(a), Start(c), Pick(b), Start(c - 7), Count(c));
    public static int OrderedPart(int a, int b, int c) =>
        string.Compare(Pick(a), Start(c), Pick(b), Start(c - 7), Count(c), System.StringComparison.Ordinal);
    public static int SearchPart(int a, int b, int c) =>
        Pick(a).IndexOf(Pick(b), Start(c), Count(c), System.StringComparison.Ordinal);

    public static int RemoveFrom(int a, int b, int c) => Fingerprint(Pick(a).Remove(b), Pick(a));
    public static int RemovePart(int a, int b, int c) => Fingerprint(Pick(a).Remove(b, c), Pick(a));
    public static int InsertAt(int a, int b, int c)
    {
        string addition = Pick(c);
        string value = Pick(a).Insert(b, addition);
        return (Fingerprint(value, Pick(a)) << 1) | ((object)value == (object)addition ? 1 : 0);
    }
    public static int Left(int a, int b, int c) => Fingerprint(Pick(a).PadLeft(b), Pick(a));
    public static int Right(int a, int b, int c) => Fingerprint(Pick(a).PadRight(b), Pick(a));
    public static int LeftUnit(int a, int b, int c) => Fingerprint(Pick(a).PadLeft(b, (char)c), Pick(a));
    public static int RightUnit(int a, int b, int c) => Fingerprint(Pick(a).PadRight(b, (char)c), Pick(a));
    public static int Trim(int a, int b, int c) => Fingerprint(Pick(a).Trim(), Pick(a));
    public static int TrimHead(int a, int b, int c) => Fingerprint(Pick(a).TrimStart(), Pick(a));
    public static int TrimTail(int a, int b, int c) => Fingerprint(Pick(a).TrimEnd(), Pick(a));
    public static int TrimUnit(int a, int b, int c) => Fingerprint(Pick(a).Trim((char)b), Pick(a));
    public static int HeadUnit(int a, int b, int c) => Fingerprint(Pick(a).TrimStart((char)b), Pick(a));
    public static int TailUnit(int a, int b, int c) => Fingerprint(Pick(a).TrimEnd((char)b), Pick(a));

    public static int Latest(int a, int b, int c) =>
        Pick(a).LastIndexOf(Pick(b), (System.StringComparison)c);
    public static int LatestFrom(int a, int b, int c) =>
        Pick(a).LastIndexOf(Pick(b), c, System.StringComparison.Ordinal);
    public static int LatestPart(int a, int b, int c) =>
        Pick(a).LastIndexOf(Pick(b), Start(c), Count(c), System.StringComparison.Ordinal);
    public static int HasText(int a, int b, int c) =>
        Pick(a).Contains(Pick(b), (System.StringComparison)c) ? 1 : 0;
    public static int HasOrdinalChar(int a, int b, int c) =>
        Pick(a).Contains((char)b, (System.StringComparison)c) ? 1 : 0;
    public static int SameText(int a, int b, int c) =>
        string.Equals(Pick(a), Pick(b), (System.StringComparison)c) ? 1 : 0;
    public static int SameInstance(int a, int b, int c) =>
        Pick(a).Equals(Pick(b), (System.StringComparison)c) ? 1 : 0;
    public static int HeadChar(int a, int b, int c) => Pick(a).StartsWith((char)b) ? 1 : 0;
    public static int TailChar(int a, int b, int c) => Pick(a).EndsWith((char)b) ? 1 : 0;
    public static int Blank(int a, int b, int c) => string.IsNullOrWhiteSpace(Pick(a)) ? 1 : 0;
}
