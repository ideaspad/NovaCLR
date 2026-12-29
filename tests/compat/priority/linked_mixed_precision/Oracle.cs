using System;
using System.IO;
using System.Reflection;

public static class Oracle
{
    // Each non-leaf fixture method makes just one direct call to the kernel.
    private static string CallSite(MethodInfo method)
    {
        byte[] bytes = method.GetMethodBody().GetILAsByteArray();
        string site = "";
        for (int i = 0; i + 4 < bytes.Length; ++i)
        {
            if (bytes[i] != 0x28 || (bytes[i + 4] != 0x06 && bytes[i + 4] != 0x0A)) continue;
            int token = BitConverter.ToInt32(bytes, i + 1);
            var target = method.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(MixedKernel) || site.Length != 0)
                throw new InvalidOperationException(method.Name);
            site = $"IL_{i:X4}\t{token:X8}\t{target.Name}";
        }
        return site.Length == 0 ? "-\t-\t-" : site;
    }

    public static void Main()
    {
        using var sites = new StreamWriter("sites.tsv");
        const BindingFlags All = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        foreach (var type in new[] { typeof(PrecisionCases), typeof(MixedKernel) })
        {
            foreach (var method in type.GetMethods(All))
            {
                sites.WriteLine($"{type.Name}::{method.Name}\t{method.MetadataToken:X8}\t{CallSite(method)}");
                if (type != typeof(PrecisionCases)) continue;
                Console.Write($"{type.Name}\t{method.Name}");
                var run = method.CreateDelegate<Func<int, int>>();
                foreach (var input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{run(input)}");
                Console.WriteLine();
            }
        }
    }
}
