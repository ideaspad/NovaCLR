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
        var types = typeof(Oracle).Assembly.GetTypes().Where(t => t.IsPublic && t.Name.EndsWith("Cases"));
        using var sites = new StreamWriter("sites.tsv");
        foreach (var type in types.OrderBy(t => t.Name, StringComparer.Ordinal))
        {
            var edit = type.GetNestedType("Update", BindingFlags.NonPublic);
            if (edit != null)
                sites.WriteLine($"{type.Name}::Invoke\t{edit.GetMethod("Invoke").MetadataToken:X8}\t-");
            var methods = type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
            foreach (var method in methods.Where(m => m.ReturnType == typeof(int)).OrderBy(m => m.MetadataToken))
            {
                string site = "-";
                if (method.Name == "DirectionControl")
                {
                    // This control has exactly one direct call. Confirm the target before using its offset.
                    var il = method.GetMethodBody().GetILAsByteArray();
                    int offset = Array.IndexOf(il, (byte)0x28);
                    if (offset < 0 || method.Module.ResolveMethod(BitConverter.ToInt32(il, offset + 1)).Name != "InOnly")
                        throw new InvalidOperationException("direction site changed");
                    site = $"IL_{offset:X4}";
                }
                sites.WriteLine($"{type.Name}::{method.Name}\t{method.MetadataToken:X8}\t{site}");
                var invoke = method.CreateDelegate<Func<int, int>>();
                Console.WriteLine($"{type.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
            }
        }
    }
}
