using System;
using System.Globalization;
using System.Resources;

#if SATELLITE
[assembly: System.Reflection.AssemblyCulture("zh-CN")]
#endif

namespace Nova.Tests;

public static class ResourceCases
{
    public static int Culture(int seed) => CultureInfo.CurrentUICulture.Name.Length + seed;

    public static int Manifest(int index)
    {
        using var input = typeof(object).Assembly
            .GetManifestResourceStream("System.Private.CoreLib.Strings.resources");
        input.Position = index;
        return input.ReadByte();
    }

    public static int Reader(int seed)
    {
        using var input = typeof(object).Assembly
            .GetManifestResourceStream("System.Private.CoreLib.Strings.resources");
        using var reader = new ResourceReader(input);
        reader.GetResourceData("ArgumentOutOfRange_StartIndex", out _, out var bytes);
        return seed + bytes.Length;
    }

    public static int Lookup(int selector)
    {
        var manager = new ResourceManager("System.Private.CoreLib.Strings", typeof(object).Assembly);
        var key = selector == 0 ? "ArgumentOutOfRange_StartIndex" :
            selector == 1 ? "IndexOutOfRange_IORaceCondition" : "Nova.Tests.Absent";
        var message = manager.GetString(key);
        var repeated = manager.GetString(key);
        if (message != repeated) return -2;
        manager.ReleaseAllResources();
        return message == null ? -1 : message.Length;
    }

    public static int LookupOnce(int seed)
    {
        var manager = new ResourceManager("System.Private.CoreLib.Strings", typeof(object).Assembly);
        return manager.GetString("ArgumentOutOfRange_StartIndex").Length + seed;
    }

    public static int Range(int start)
    {
        int trace = 0;
        try
        {
            try { Array.Fill(new int[1], 1, start, 1); }
            finally { trace = 10 * trace + 2; }
        }
        catch (ArgumentOutOfRangeException e) when ((trace = trace * 10 + 1) == 1)
        {
            trace = trace * 10 + (e.ParamName == "startIndex" ? 3 : 4);
        }
        return trace;
    }
}
