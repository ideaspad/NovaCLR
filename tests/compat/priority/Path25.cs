using System;
using System.IO;
using System.IO.Enumeration;

public static class Path25Cases
{
    private static int Hash(string s)
    {
        int h = 17;
        for (int i = 0; i < s.Length; ++i) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static string Sample(int x)
    {
        if (x == 0) return "readme.TXT";
        if (x == 1) return "dir/a.b.c";
        if (x == -1) return "a.";
        return x < 0 ? "a" : "";
    }

    public static int Translate(int x)
    {
        string expression = x == 0 ? "*.*" : x == 1 ? "a*.": x == -1 ? "?.*" : x < 0 ? null : "x.?.*";
        return Hash(FileSystemName.TranslateWin32Expression(expression));
    }

    public static int Simple(int x)
    {
        ReadOnlySpan<char> name = Sample(x).AsSpan();
        return (FileSystemName.MatchesSimpleExpression("*.txt".AsSpan(), name) ? 1 : 0)
            | (FileSystemName.MatchesSimpleExpression("*.txt".AsSpan(), name, false) ? 2 : 0)
            | (FileSystemName.MatchesSimpleExpression("*a?*".AsSpan(), name, true) ? 4 : 0)
            | (FileSystemName.MatchesSimpleExpression("dir/?.?.?".AsSpan(), name) ? 8 : 0)
            | (FileSystemName.MatchesSimpleExpression("*".AsSpan(), name) ? 16 : 0);
    }

    public static int Win32(int x)
    {
        ReadOnlySpan<char> name = Sample(x).AsSpan();
        string translated = FileSystemName.TranslateWin32Expression("a?.*");
        return (FileSystemName.MatchesWin32Expression(translated.AsSpan(), name) ? 1 : 0)
            | (FileSystemName.MatchesWin32Expression("<".AsSpan(), name) ? 2 : 0)
            | (FileSystemName.MatchesWin32Expression("a\"".AsSpan(), name, false) ? 4 : 0)
            | (FileSystemName.MatchesWin32Expression("<.TXT".AsSpan(), name) ? 8 : 0)
            | (FileSystemName.MatchesWin32Expression("<.c".AsSpan(), name) ? 16 : 0);
    }

    public static int Escapes(int x)
    {
        string s = x == 0 ? "a*" : x == 1 ? "a?" : x == -1 ? "aX" : x < 0 ? "a>" : "a\\";
        ReadOnlySpan<char> name = s.AsSpan();
        return (FileSystemName.MatchesSimpleExpression(@"a\*".AsSpan(), name) ? 1 : 0)
            | (FileSystemName.MatchesSimpleExpression(@"a\?".AsSpan(), name) ? 2 : 0)
            | (FileSystemName.MatchesWin32Expression(@"a\>".AsSpan(), name) ? 4 : 0)
            | (FileSystemName.MatchesWin32Expression(@"a\\".AsSpan(), name) ? 8 : 0);
    }

    public static int Slice(int x)
    {
        ReadOnlySpan<char> p = "#Ä?*.dat#".AsSpan().Slice(1, 7);
        string s = x == 0 ? "ä文.dat" : x == 1 ? "Ä文.DAT" : x == -1 ? "Äxy.dat" : x < 0 ? "Ä.dat" : "Ä😺.dat";
        return (FileSystemName.MatchesSimpleExpression(p, s.AsSpan(), false) ? 1 : 0)
            | (FileSystemName.MatchesWin32Expression(p, s.AsSpan(), true) ? 2 : 0);
    }

    public static int Parts(int x)
    {
        string[] names = { "ignored", "dir/", x == 0 ? "/new/" : "", Sample(x), "end" };
        var slice = new ReadOnlySpan<string>(names, 1, 3);
        return Hash(Path.Join(slice)) * 31 + Hash(Path.Combine(slice));
    }

    public static int Separators(int x)
    {
        bool windows = Path.IsPathFullyQualified("C:/");
        return x ^ ((Path.DirectorySeparatorChar == (windows ? '\\' : '/') ? 1 : 0)
            | (Path.AltDirectorySeparatorChar == '/' ? 2 : 0)
            | (Path.PathSeparator == (windows ? ';' : ':') ? 4 : 0)
            | (Path.VolumeSeparatorChar == (windows ? ':' : '/') ? 8 : 0));
    }
}
