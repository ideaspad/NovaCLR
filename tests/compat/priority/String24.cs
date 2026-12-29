using System;
using System.IO;

public static class String24Cases
{
    private static int Check(string result)
    {
        int hash = result.Length;
        for (int i = 0; i < result.Length; i++) hash = unchecked(hash * 31 + result[i]);
        return hash;
    }

    public static int FileName(int x)
    {
        string path = x < 0 ? "dir/sub/" : x == 0 ? "abc" : "dir/sub/αβ.😀";
        return Check(Path.GetFileName(path.AsSpan()).ToString());
    }

    public static int ReadOnlySlice(int x)
    {
        string text = "pA\0\uD83D\uDE00Bq";
        return Check(text.AsSpan(1, 5).Slice(x & 3, 2).ToString());
    }

    public static int WriteableSnapshot(int x)
    {
        char[] buffer = new char[6];
        Span<char> writable = buffer.AsSpan(1, 4);
        writable.Fill((char)x);
        writable[1] = '\0';
        writable[2] = '\uDFFF';
        string saved = writable.ToString();
        ReadOnlySpan<char> read = writable;
        writable.Fill('x');
        return Check(saved) ^ Check(read.ToString());
    }

    public static int EmptyStrings(int x)
    {
        Span<char> writable = default;
        ReadOnlySpan<char> read = default;
        return writable.ToString().Length + read.ToString().Length +
               "ABCD".AsSpan(x & 3, 0).ToString().Length;
    }

    public static int NestedViews(int x)
    {
        char[] chars = "ABBACCAD".ToCharArray();
        Span<char> middle = new Span<char>(chars, 1, 6);
        ReadOnlySpan<char> read = middle.Slice(1, 4);
        middle[2] = (char)x;
        return Check(middle.Slice(2).ToString()) ^ Check(read.Slice(1, 2).ToString());
    }
}
