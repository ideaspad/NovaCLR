using System;
using System.IO;

public static class Path23Cases
{
    private static int Hash(string s)
    {
        if (s == null) return -77;
        int h = 1;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static string Sample(int x)
    {
        if (x == 0) return "dir/a.b.txt";
        if (x == 1) return "a/.dot";
        if (x == -1) return "folder/";
        if (x < 0) return "tail.";
        return "目录/文件";
    }

    public static int File(int x)
    {
        string s = Sample(x);
        return Hash(Path.GetFileName(s)) * 31 + Hash(Path.GetFileNameWithoutExtension(s));
    }

    public static int Extension(int x)
    {
        string s = Sample(x);
        return Hash(Path.GetExtension(s)) * 2 + (Path.HasExtension(s) ? 1 : 0);
    }

    public static int Parent(int x)
    {
        string s = Sample(x);
        return Hash(Path.GetDirectoryName(s)) * 31 + Hash(Path.GetPathRoot(s));
    }

    public static int Change(int x)
    {
        string s = Sample(x);
        return Hash(Path.ChangeExtension(s, x < 0 ? null : "csv")) + Hash(Path.ChangeExtension(s, ".a.b"));
    }

    public static int Root(int x)
    {
        string s = x == 0 ? "/x" : Sample(x);
        return (Path.IsPathRooted(s) ? 4 : 0) + (Path.IsPathFullyQualified(Sample(x)) ? 2 : 0)
            + (Path.EndsInDirectorySeparator(s) ? 1 : 0) + Hash(Path.TrimEndingDirectorySeparator(s)) * 8;
    }

    public static int Empty(int x)
    {
        string s = x > 0 ? "" : null;
        return Hash(Path.GetDirectoryName(s)) + Hash(Path.GetExtension(s)) + Hash(Path.GetPathRoot(s))
            + Hash(Path.GetFileName(s)) + Hash(Path.ChangeExtension(s, "log"));
    }

    public static int Combine(int x)
    {
        string s = Sample(x);
        return Hash(Path.Combine("a/", s)) + Hash(Path.Combine("", "b/", s))
            + Hash(Path.Combine("d/", "", "e/", s)) + Hash(Path.Combine("discard", "/root"));
    }

    public static int Join(int x)
    {
        string s = Sample(x);
        return Hash(Path.Join("a/", s)) + Hash(Path.Join("", "/b/", s))
            + Hash(Path.Join("d/", null, "e/", s)) + Hash(Path.Join("keep", "/root"));
    }

    public static int List(int x)
    {
        string[] parts = { "a/", "", "b/", Sample(x) };
        return Hash(Path.Combine(parts)) * 31 + Hash(Path.Join(parts));
    }

    public static int Missing(int x)
    {
        try
        {
            if (x == 0) return Path.IsPathFullyQualified((string)null) ? 1 : 0;
            if (x < 0) return Hash(Path.Combine(null, "a"));
            return Hash(Path.Combine("a", null));
        }
        catch (ArgumentNullException error) { return Hash(error.ParamName); }
    }

    public static int View(int x)
    {
        ReadOnlySpan<char> s = Sample(x).AsSpan();
        return Hash(new string(Path.GetFileName(s))) * 31 + Hash(new string(Path.GetFileNameWithoutExtension(s)))
            + Hash(new string(Path.GetExtension(s))) + (Path.HasExtension(s) ? 1 : 0);
    }

    public static int ViewDirectory(int x)
    {
        ReadOnlySpan<char> s = Sample(x).AsSpan();
        return Hash(new string(Path.GetDirectoryName(s))) + Hash(new string(Path.GetPathRoot(s)))
            + Hash(new string(Path.TrimEndingDirectorySeparator(s))) + (Path.IsPathRooted(s) ? 1 : 0)
            + (Path.IsPathFullyQualified(s) ? 2 : 0) + (Path.EndsInDirectorySeparator(s) ? 4 : 0);
    }

    public static int ViewJoin(int x)
    {
        ReadOnlySpan<char> s = Sample(x).AsSpan();
        ReadOnlySpan<char> a = "a/".AsSpan();
        return Hash(Path.Join(a, s)) + Hash(Path.Join(a, a, s)) + Hash(Path.Join(a, a, a, s));
    }

    public static int TryJoin(int x)
    {
        ReadOnlySpan<char> s = Sample(x).AsSpan();
        ReadOnlySpan<char> a = "a/".AsSpan();
        Span<char> output = new char[x < 0 ? 2 : 40];
        int n;
        bool ok = x == 0 ? Path.TryJoin(a, s, output, out n) : Path.TryJoin(a, a, s, output, out n);
        return ok ? Hash(new string(output.Slice(0, n))) : n;
    }

    public static int InvalidSets(int x)
    {
        char[] names = Path.GetInvalidFileNameChars();
        char[] paths = Path.GetInvalidPathChars();
        int n = 0;
        for (int i = 0; i < names.Length; i++) if (names[i] == 0 || names[i] == '/') n++;
        for (int i = 0; i < paths.Length; i++) if (paths[i] == 0) n++;
        return n + x;
    }
}
