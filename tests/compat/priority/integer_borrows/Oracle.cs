using System;
using System.IO;
using System.Linq;
using System.Reflection;

public static class Oracle
{
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException("reference runtime changed");
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        var types = typeof(Oracle).Assembly.GetTypes().Where(t => t.IsPublic && t != typeof(Oracle));
        using var sites = new StreamWriter("sites.tsv");
        foreach (var type in types.OrderBy(t => t.Name, StringComparer.Ordinal))
        {
            var edit = type.GetNestedType("Edit", BindingFlags.NonPublic);
            var counter = type.GetNestedType("Counter", BindingFlags.NonPublic);
            var forward = type.GetMethod("Forward", BindingFlags.Static | BindingFlags.NonPublic);
            sites.WriteLine($"{type.Name}\t{type.GetMethod("Offset").MetadataToken:X8}\t" +
                            $"{edit.GetMethod("Invoke").MetadataToken:X8}\t{forward.MetadataToken:X8}\t" +
                            $"{counter.GetMethod("Step").MetadataToken:X8}\t{counter.GetField("Count").MetadataToken:X8}");
            var methods = type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
            foreach (var method in methods.Where(m => m.ReturnType == typeof(int)).OrderBy(m => m.MetadataToken))
            {
                var invoke = method.CreateDelegate<Func<int, int>>();
                Console.WriteLine($"{type.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
            }
        }
    }
}
