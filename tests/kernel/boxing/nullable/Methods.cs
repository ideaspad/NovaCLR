using System;
using System.Reflection;

internal static class Methods
{
    private static void Main()
    {
        Console.WriteLine("name,token_hex");
        foreach (var method in new MethodBase[] {
            typeof(int?).GetConstructor(new[] { typeof(int) }),
            typeof(int?).GetProperty("HasValue").GetMethod,
            typeof(int?).GetMethod("GetValueOrDefault", Type.EmptyTypes)
        })
            Console.WriteLine($"{method.Name},{method.MetadataToken:x}");
    }
}
