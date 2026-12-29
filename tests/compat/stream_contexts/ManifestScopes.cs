using System;
using System.Reflection;
using Warehouse.Other;

public static class ManifestScopes
{
    public static int Imported(int x)
    {
        var type = typeof(Carrier);
        if (type.Namespace != "Warehouse.Other") return -197;
        using var input = Assembly.GetExecutingAssembly().GetManifestResourceStream(type, "Payload");
        return input.ReadByte() ^ x;
    }

    public static int Registered(int x)
    {
        var type = typeof(Unit);
        if (type.Namespace != "Warehouse.Other") return -197;
        using var input = Assembly.GetExecutingAssembly().GetManifestResourceStream(type, "Payload");
        return input.ReadByte() ^ x;
    }

    public static int Framework(int x) => (typeof(StringComparison).Namespace == "System" ? 16 : 0) ^ x;

    private static void Write(string method, Func<int, int> call)
    {
        Console.Write("ManifestScopes\t" + method);
        foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue }) Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Imported), Imported);
        Write(nameof(Registered), Registered);
        Write(nameof(Framework), Framework);
    }
}
