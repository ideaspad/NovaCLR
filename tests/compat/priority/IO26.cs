using System;
using System.IO;
using System.IO.Compression;

public static class IO26Cases
{
    public static int FileDefaults(int x)
    {
        var f = new FileStreamOptions();
        if (f.Mode != FileMode.Open || f.Access != FileAccess.Read || f.Share != FileShare.Read)
            return x ^ 1;
        if (f.Options != FileOptions.None || f.BufferSize != 4096 || f.PreallocationSize != 0)
            return x ^ 2;
        return x;
    }

    public static int FileAliases(int x)
    {
        var a = new FileStreamOptions();
        var b = new FileStreamOptions();
        var target = (x & 1) == 0 ? a : b;
        target.Mode = FileMode.Append;
        target.Access = FileAccess.Write;
        target.Options = FileOptions.WriteThrough | FileOptions.SequentialScan;
        target.Share = FileShare.ReadWrite | FileShare.Inheritable;
        target.BufferSize = x & int.MaxValue;
        target.PreallocationSize = (1L << 37) + x;
        return unchecked((int)a.Mode * 11 + (int)b.Access * 5 + (int)b.Options +
            (int)a.Share * 7 + a.BufferSize + (int)(b.PreallocationSize >> 32));
    }

    public static int FileLimits(int x)
    {
        var f = new FileStreamOptions();
        int n = 0;
        try { f.Mode = (FileMode)0; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") n++; }
        try { f.Access = (FileAccess)4; }
        catch (ArgumentOutOfRangeException) { n += 2; }
        try { f.Share = (FileShare)8; }
        catch (ArgumentOutOfRangeException) { n += 4; }
        try { f.Options = (FileOptions)1; }
        catch (ArgumentOutOfRangeException) { n += 8; }
        try { f.BufferSize = -1; }
        catch (ArgumentOutOfRangeException) { n += 16; }
        try { f.PreallocationSize = long.MinValue; }
        catch (ArgumentOutOfRangeException) { n += 32; }
        return unchecked(x + n + (int)f.Mode + (int)f.Access + (int)f.Share +
            (int)f.Options + f.BufferSize + (int)(f.PreallocationSize >> 32));
    }

    public static int Enumeration(int x)
    {
        var e = new EnumerationOptions();
        if (!e.IgnoreInaccessible || e.RecurseSubdirectories || e.ReturnSpecialDirectories ||
            e.MatchType != MatchType.Simple || e.MatchCasing != MatchCasing.PlatformDefault ||
            e.MaxRecursionDepth != int.MaxValue || e.BufferSize != 0 ||
            e.AttributesToSkip != (FileAttributes.Hidden | FileAttributes.System)) return -1;
        e.BufferSize = x;
        e.RecurseSubdirectories = (x & 1) != 0;
        e.IgnoreInaccessible = x == 0;
        e.ReturnSpecialDirectories = x < 0;
        e.MatchType = MatchType.Win32;
        e.MatchCasing = MatchCasing.CaseInsensitive;
        e.MaxRecursionDepth = x & 255;
        e.AttributesToSkip = FileAttributes.Archive;
        return unchecked(e.BufferSize + (e.RecurseSubdirectories ? 1 : 0) +
            (e.IgnoreInaccessible ? 2 : 0) + (e.ReturnSpecialDirectories ? 4 : 0) +
            (int)e.MatchType * 8 + (int)e.MatchCasing * 16 + e.MaxRecursionDepth +
            (int)e.AttributesToSkip);
    }

    public static int Depth(int x)
    {
        var e = new EnumerationOptions { MaxRecursionDepth = 0 };
        try { e.MaxRecursionDepth = x; }
        catch (ArgumentOutOfRangeException ex)
        {
            return e.MaxRecursionDepth + (ex.ParamName == "value" ? -7 : -8);
        }
        return e.MaxRecursionDepth;
    }

    public static int Brotli(int x)
    {
        var b = new BrotliCompressionOptions();
        if (b.Quality != 4) return -2;
        b.Quality = 11;
        try { b.Quality = x; }
        catch (ArgumentOutOfRangeException) { return b.Quality + 9; }
        return b.Quality;
    }

    public static int BrotliBound(int x)
    {
        try { return BrotliEncoder.GetMaxCompressedLength(x); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "inputSize" ? -1 : -2; }
    }

    public static int BrotliBlocks(int x)
    {
        int result = BrotliEncoder.GetMaxCompressedLength(16384 + (x & 3) - 1);
        result ^= BrotliEncoder.GetMaxCompressedLength(2146959481);
        try { return result ^ BrotliEncoder.GetMaxCompressedLength(2146959482); }
        catch (ArgumentOutOfRangeException) { return result; }
    }

    public static int ZLib(int x)
    {
        var z = new ZLibCompressionOptions();
        if (z.CompressionLevel != -1 || z.CompressionStrategy != ZLibCompressionStrategy.Default) return -2;
        z.CompressionLevel = 9;
        z.CompressionStrategy = (ZLibCompressionStrategy)4;
        try { z.CompressionLevel = x; }
        catch (ArgumentOutOfRangeException) { z.CompressionLevel = -1; }
        try { z.CompressionStrategy = (ZLibCompressionStrategy)x; }
        catch (ArgumentOutOfRangeException) { return z.CompressionLevel + (int)z.CompressionStrategy * 7; }
        return z.CompressionLevel + (int)z.CompressionStrategy * 13;
    }

    public static int EventArgs(int x)
    {
        var e = new FileSystemEventArgs(WatcherChangeTypes.Created, "d", (x & 1) == 0 ? null : "name");
        return e.FullPath.Length * 7 + (int)e.ChangeType + (e.Name == null ? -3 : e.Name.Length);
    }

    public static int Rename(int x)
    {
        var e = new RenamedEventArgs(WatcherChangeTypes.Renamed, "dir/", "/new", x == 0 ? null : "old");
        if (e.Name != "/new" || e.FullPath != "dir//new" || e.ChangeType != WatcherChangeTypes.Renamed)
            return -2;
        return e.OldFullPath.Length * 11 + (e.OldName == null ? -1 : e.OldName.Length);
    }

    public static int BadDirectory(int x)
    {
        try { return new FileSystemEventArgs(WatcherChangeTypes.All, null, "name").FullPath.Length; }
        catch (ArgumentNullException e) { return e.ParamName == "directory" ? x : -2; }
    }
}
