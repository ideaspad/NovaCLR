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
        const BindingFlags declared = BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly;
        using var sites = new StreamWriter("sites.tsv");
        foreach (var target in new[] { typeof(BorrowExtensions), typeof(ExchangeBridge), typeof(LocalBridge) })
            foreach (var method in target.GetMethods(declared))
                sites.WriteLine($"{target.Name}::{method.Name}\t{method.MetadataToken:X8}");
        foreach (var type in types.OrderBy(t => t.Name, StringComparer.Ordinal))
        {
            var edit = type.GetNestedTypes(BindingFlags.NonPublic).Single(t => t.BaseType == typeof(MulticastDelegate));
            sites.WriteLine($"{type.Name}::Invoke\t{edit.GetMethod("Invoke").MetadataToken:X8}");
            foreach (var method in type.GetMethods(declared).OrderBy(m => m.MetadataToken))
            {
                var invoke = method.CreateDelegate<Func<int, int>>();
                sites.WriteLine($"{type.Name}::{method.Name}\t{method.MetadataToken:X8}");
                if (method.Name == "DirectionControl" || method.Name == "Property")
                {
                    var il = method.GetMethodBody().GetILAsByteArray();
                    int at = Array.IndexOf(il, (byte)0x28);
                    var name = method.Name == "Property" ? "get_EmptySlot" : "InOnly";
                    if (at < 0 || method.Module.ResolveMethod(BitConverter.ToInt32(il, at + 1)).Name != name)
                        throw new InvalidOperationException("control site changed");
                    sites.WriteLine($"{type.Name}::{method.Name}@site\tIL_{at:X4}");
                }
                Console.WriteLine($"{type.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
            }
        }
    }
}
