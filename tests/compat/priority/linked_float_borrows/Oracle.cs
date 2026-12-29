using System;
using System.IO;
using System.Reflection;

public static class Oracle
{
    // Each caller in this fixture has at most one direct call into FloatKernel.
    private static string Site(MethodInfo method)
    {
        var bytes = method.GetMethodBody().GetILAsByteArray();
        string site = "";
        for (int i = 0; i + 4 < bytes.Length; ++i)
        {
            if (bytes[i] != 0x28 || (bytes[i + 4] != 0x06 && bytes[i + 4] != 0x0A)) continue;
            int token = BitConverter.ToInt32(bytes, i + 1);
            var target = method.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(FloatKernel)) continue;
            if (!target.IsStatic || site.Length != 0) throw new InvalidOperationException(method.Name);
            site = $"IL_{i:X4}\t{token:X8}\t{target.Name}";
        }
        if (method.Name == nameof(FloatKernel.WriteThenDivide))
        {
            int offset = Array.IndexOf(bytes, (byte)0x5B);
            if (offset < 0 || Array.LastIndexOf(bytes, (byte)0x5B) != offset)
                throw new InvalidOperationException("expected one div");
            site = $"IL_{offset:X4}\t00000000\t-";
        }
        return site.Length == 0 ? "-\t-\t-" : site;
    }

    public static void Main()
    {
        using var sites = new StreamWriter("sites.tsv");
        const BindingFlags All = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        foreach (var type in new[] { typeof(FloatCases), typeof(FloatKernel) })
        {
            foreach (var method in type.GetMethods(All))
            {
                sites.WriteLine($"{type.Name}::{method.Name}\t{method.MetadataToken:X8}\t{Site(method)}");
                if (type != typeof(FloatCases) || !method.IsPublic) continue;
                var run = method.CreateDelegate<Func<int, int>>();
                Console.Write($"{type.Name}\t{method.Name}");
                foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{run(x)}");
                Console.WriteLine();
            }
        }
    }
}
