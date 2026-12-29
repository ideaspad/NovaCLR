using System;
using System.IO;

public static class Path24Cases
{
    private static bool Windows() => Path.IsPathFullyQualified("C:/");

    private static int Hash(string s)
    {
        if (s == null) return -1;
        int h = 17;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int Portable(string s)
    {
        bool windows = Windows();
        int h = 17;
        for (int i = windows && s.Length > 1 && s[1] == ':' ? 2 : 0; i < s.Length; i++)
            h = unchecked(h * 31 + (windows && s[i] == '\\' ? '/' : s[i]));
        return h;
    }

    public static int DevicePrefix(int x)
    {
        string path = x == 0 ? "/??/C:/file" : x == 1 ? "/??/share" :
            x == -1 ? "/??/dir/" : x < 0 ? "/??/a.b" : "/??/C:/";
        ReadOnlySpan<char> view = path.AsSpan();
        return Hash(Path.GetFileName(path)) + Hash(new string(Path.GetPathRoot(view))) * 31
            + Hash(new string(Path.GetDirectoryName(view))) * 13;
    }

    public static int Absolute(int x)
    {
        string path = x == 0 ? "/a/b/../../c" : x == 1 ? "/a/./b///" :
            x == -1 ? "/../../x/" : x < 0 ? "/目录/./文件" : "/a/b/..";
        return Portable(Path.GetFullPath(Windows() ? "C:" + path : path));
    }

    public static int WithBase(int x)
    {
        string path = x == 0 ? "../sibling/file" : x == 1 ? "folder//./inner/" :
            x == -1 ? "../../../../outside" : x < 0 ? "" : "/new/root";
        return Portable(Path.GetFullPath(path, Windows() ? "C:/root/folder" : "/root/folder"));
    }

    public static int Relative(int x)
    {
        string path = x == 0 ? "/root/dir/sibling/" : x == 1 ? "/root/dir/." :
            x == -1 ? "/root/" : x < 0 ? "/root/directory" : "/other/./next";
        return Portable(Path.GetRelativePath(Windows() ? "C:/root/dir" : "/root/dir",
            Windows() ? "C:" + path : path));
    }

    public static int Volume(int x)
    {
        if (Windows())
        {
            if (x == 0) return Portable(Path.GetFullPath("C:../leaf", "C:/x/y"));
            if (x == 1) return Hash(Path.GetFullPath("D:leaf", "C:/x/y")) - Hash(@"D:\leaf");
            if (x == -1) return Hash(Path.GetRelativePath("C:/x", "D:/z")) - Hash(@"D:\z");
            if (x < 0) return Portable(Path.GetRelativePath("C:/X", "c:/x/y/z"));
            return Hash(Path.GetFullPath("../leaf", "//server/share/f")) - Hash(@"\\server\share\leaf");
        }
        if (x == 0) return Portable(Path.GetFullPath("../leaf", "/x/y"));
        if (x == 1) return Hash(Path.GetFullPath("D:leaf", "/x/y")) - Hash("/x/y/D:leaf");
        if (x == -1) return Hash(Path.GetRelativePath("/x", "/z")) - Hash("../z");
        if (x < 0) return Portable(Path.GetRelativePath("/x", "/x/y/z"));
        return Hash(Path.GetFullPath(@"a\b", "/dir")) - Hash(@"/dir/a\b");
    }

    public static int NullPath(int x)
    {
        try
        {
            if (x == 0) return Hash(Path.GetFullPath(null));
            if (x == 1) return Hash(Path.GetFullPath("x", null));
            if (x == -1) return Hash(Path.GetFullPath(null, null));
            if (x < 0) return Hash(Path.GetRelativePath(null, "x"));
            return Hash(Path.GetRelativePath("x", null));
        }
        catch (ArgumentNullException error) { return Hash(error.ParamName); }
    }

    public static int InvalidPath(int x)
    {
        try
        {
            if (x == 0) return Hash(Path.GetFullPath(""));
            if (x == 1) return Hash(Path.GetFullPath("x", "relative"));
            if (x == -1) return Hash(Path.GetFullPath("a\0b"));
            if (x < 0) return Hash(Path.GetRelativePath("", "x"));
            return Hash(Path.GetRelativePath("x", ""));
        }
        catch (ArgumentNullException) { return -2; }
        catch (ArgumentException error) { return Hash(error.ParamName); }
    }
}
