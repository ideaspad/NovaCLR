using System;

public static class Entry
{
    public static int Pair(int x)
    {
        var source = new Version(x & 255, (x >> 8) & 255);
        var copy = (Version)source.Clone();
        return copy.Major + 31 * copy.Minor + 137 * copy.Build + 173 * copy.Revision;
    }

    public static int Triple(int x)
    {
        var source = new Version(11, x & 2047, x & int.MaxValue);
        var copy = (Version)source.Clone();
        return copy.Major + 31 * copy.Minor + 137 * copy.Build + 173 * copy.Revision;
    }

    public static int Quad(int x)
    {
        var source = new Version(x & int.MaxValue, 0, 87, (x ^ 0x1020ffff) & int.MaxValue);
        var copy = (Version)source.Clone();
        return copy.Major + 31 * copy.Minor + 137 * copy.Build + 173 * copy.Revision;
    }

    public static int Default(int x)
    {
        var copy = (Version)new Version().Clone();
        return copy.Major + 31 * copy.Minor + 137 * copy.Build + 173 * copy.Revision + x;
    }

    public static int Revision(int x)
    {
        var source = new Version(1, 2, 3, x & int.MaxValue);
        var copy = (Version)source.Clone();
        return 103 * copy.MajorRevision + copy.MinorRevision;
    }

    public static int Identities(int x)
    {
        var source = new Version(x & int.MaxValue, 7);
        object first = source.Clone();
        object second = source.Clone();
        if (ReferenceEquals(first, second) || ReferenceEquals(source, first)) return -1;
        GC.Collect();
        var copy = (Version)first;
        return ReferenceEquals(first, copy) ? copy.Major : -2;
    }

    public static int Typed(int x)
    {
        var original = new Version(5, 6, 7, x & int.MaxValue);
        var copy = (Version)original.Clone();
        return ReferenceEquals(original, copy) ? -1 : copy.Revision;
    }

    public static int Repeated(int x)
    {
        var source = new Version(5, 9, x & int.MaxValue);
        for (int i = 0; i < 5; ++i) source = (Version)source.Clone();
        return source.Build + source.Revision;
    }

    public static int Test(int x)
    {
        object copy = new Version(0, x & int.MaxValue).Clone();
        if (copy is OperatingSystem) return -1;
        return copy is Version v ? v.Minor : -2;
    }

    public static int Invalid(int x)
    {
        object copy = new Version(1, 2).Clone();
        try { return ((OperatingSystem)copy).Version.Major; }
        catch (InvalidCastException) { return ((Version)copy).Minor ^ x; }
    }

    public static int NullCast(int x)
    {
        object absent = null;
        return (Version)absent == null ? x : ~x;
    }

    public static int NullCall(int x)
    {
        Version source = null;
        try { return ((Version)source.Clone()).Major; }
        catch (NullReferenceException) { return x; }
    }

    public static int Parsed(int x)
    {
        var source = Version.Parse("8.9.100.65535");
        var copy = (Version)source.Clone();
        return copy.Major ^ copy.Minor ^ copy.Build ^ copy.MinorRevision ^ x;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            Pair, Triple, Quad, Default, Revision, Identities, Typed, Repeated,
            Test, Invalid, NullCast, NullCall, Parsed
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
