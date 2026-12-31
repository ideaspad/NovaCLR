using System;
using System.IO;

internal static class ResourceReference
{
    static void Main(string[] args)
    {
        var core = typeof(object).Assembly;
        foreach (var name in core.GetManifestResourceNames())
            Console.WriteLine(name);

        const string key = "System.Private.CoreLib.Strings.resources";
        using var input = core.GetManifestResourceStream(key)
            ?? throw new InvalidOperationException("Missing reference resource");

        // The private native interface receives a terminated UTF-16 name.
        // The same managed key still contains all code units after the NUL.
        foreach (var suffix in new[] { "\0", "\0tail", "\0\ud800" })
        {
            using var named = core.GetManifestResourceStream(key + suffix);
            if (named == null || named.Length != input.Length)
                throw new InvalidOperationException("Unexpected resource name marshalling");
            for (long i = 0; i < input.Length; ++i)
                if (named.ReadByte() != input.ReadByte())
                    throw new InvalidOperationException("Unexpected resource contents");
            input.Position = 0;
            Console.WriteLine($"Terminated name suffix={suffix.Length} length={named.Length}");
        }
        try
        {
            using var ignored = core.GetManifestResourceStream("\0" + key);
            throw new InvalidOperationException("Missing empty name exception");
        }
        catch (ArgumentException error) when (error.GetType() == typeof(ArgumentException))
        {
            Console.WriteLine($"{error.GetType()} 0x{error.HResult:x8} {error.Message}");
        }
        using var output = File.Create(args[0]);
        input.CopyTo(output);
        Console.WriteLine(input.Length);
    }
}
