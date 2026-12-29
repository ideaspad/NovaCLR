#nullable disable
using System;
using System.Text;

public static class MoreJoinCases
{
    private static int Hash(string text)
    {
        int result = text.Length;
        for (int i = 0; i < text.Length; ++i)
            result = unchecked(result * 31 + text[i]);
        return result;
    }

    public static int Strings(int x)
    {
        string[] names = new string[5];
        names[0] = "left";
        names[1] = x > 0 ? "A" : "";
        names[3] = "B\0C";
        names[4] = "right";
        ReadOnlySpan<string> view = new ReadOnlySpan<string>(names, 1, 3);
        string a = string.Concat(view);
        string b = string.Join(x == 0 ? null : "::", view);
        names[2] = "\u03a9";
        string c = string.Join('|', view);
        return unchecked(Hash(a) + 3 * Hash(b) + 7 * Hash(c));
    }

    public static int Objects(int x)
    {
        object[] mixed = new object[5];
        mixed[0] = x;
        mixed[1] = "\u4e2d";
        mixed[3] = x < 0;
        mixed[4] = (char)('a' + (x & 7));
        ReadOnlySpan<object> view = mixed;
        string a = string.Concat(view);
        string b = string.Join('\0', view);
        mixed[0] = "replaced";
        string c = string.Join(x == 0 ? null : "::", view);
        return unchecked(Hash(a) + 3 * Hash(b) + 7 * Hash(c));
    }

    public static int BuilderStrings(int x)
    {
        string[] names = new string[3];
        names[0] = x == 0 ? null : "start";
        names[2] = x > 0 ? "end" : "";
        ReadOnlySpan<string> view = names;
        var builder = new StringBuilder();
        builder.Append("[").AppendJoin('_', view).AppendJoin(x < 0 ? null : "//", view).Append("]");
        return Hash(builder.ToString());
    }

    public static int BuilderObjects(int x)
    {
        object[] mixed = new object[5];
        mixed[0] = "ignore";
        mixed[1] = x;
        mixed[3] = "tail";
        mixed[4] = 71;
        ReadOnlySpan<object> view = new ReadOnlySpan<object>(mixed, 1, 3);
        var builder = new StringBuilder();
        builder.AppendJoin('!', view);
        mixed[2] = x > 0;
        builder.AppendJoin("::", view);
        return Hash(builder.ToString());
    }

    public static int EmptyAndSingle(int x)
    {
        string word = x < 0 ? "negative" : "other";
        string[] names = new string[2];
        names[0] = word;
        ReadOnlySpan<string> single = new ReadOnlySpan<string>(names, 0, 1);
        ReadOnlySpan<string> empty = new ReadOnlySpan<string>(names, 2, 0);
        ReadOnlySpan<object> none = (object[])null;
        int result = 0;
        if (object.ReferenceEquals(string.Join(":", single), word)) result |= 1;
        if (object.ReferenceEquals(string.Concat(single), word)) result |= 2;
        if (string.Concat(empty).Length == 0) result |= 4;
        if (string.Join('|', none).Length == 0) result |= 8;
        return result + new StringBuilder("ok").AppendJoin('*', empty).AppendJoin("-", none).Length;
    }
}
