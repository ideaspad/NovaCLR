using System;
using System.Globalization;
using System.Reflection;
using System.Resources;

namespace Warehouse.Locale
{
    public class Group { public class Item { } }
}

namespace Warehouse.Other
{
    public class Group { public class Nested { public class Item { } } }
}

namespace Warehouse.Absent
{
    public class Group { public class Item { } }
}

public class Group { public class Item { } }

public static class ResourceNamespaces
{
    public static int ByType(int x)
    {
        var a = new ResourceManager(typeof(Warehouse.Locale.Group.Item));
        var b = new ResourceManager(typeof(Warehouse.Other.Group.Nested.Item));
        var c = new ResourceManager(typeof(Group.Item));
        int flags = a.BaseName == "Warehouse.Locale.Item" ? 1 : 0;
        if (b.BaseName == "Warehouse.Other.Item") flags |= 2;
        if (c.BaseName == "Item") flags |= 4;
        if (a.GetString("Origin", CultureInfo.InvariantCulture) == "locale") flags |= 8;
        if (b.GetString("Origin", CultureInfo.InvariantCulture) == "other") flags |= 16;
        if (c.GetString("Origin", CultureInfo.InvariantCulture) == "global") flags |= 32;
        a.ReleaseAllResources();
        if (a.GetString("Origin", CultureInfo.InvariantCulture) == "locale") flags |= 64;
        return flags ^ x;
    }

    public static int Explicit(int x)
    {
        var owner = Assembly.GetExecutingAssembly();
        var a = new ResourceManager("Warehouse.Locale.Item", owner);
        var b = new ResourceManager("Warehouse.Other.Item", owner);
        var c = new ResourceManager("Item", owner);
        int flags = a.GetString("Origin", CultureInfo.InvariantCulture) == "locale" ? 1 : 0;
        if (b.GetString("Origin", CultureInfo.InvariantCulture) == "other") flags |= 2;
        if (c.GetString("Origin", CultureInfo.InvariantCulture) == "global") flags |= 4;
        return flags ^ x;
    }

    public static int Missing(int x)
    {
        var absent = new ResourceManager(typeof(Warehouse.Absent.Group.Item));
        int flags = absent.BaseName == "Warehouse.Absent.Item" ? 1 : 0;
        try { absent.GetString("Origin", CultureInfo.InvariantCulture); }
        catch (MissingManifestResourceException) { flags |= 2; }
        return flags ^ x;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("ResourceNamespaces\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(ByType), ByType);
        Write(nameof(Explicit), Explicit);
        Write(nameof(Missing), Missing);
    }
}
