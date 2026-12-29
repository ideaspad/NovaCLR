extern alias West;
using System;
using System.Reflection;
using System.Runtime.Loader;
using EastCatalog = Domains.Catalog;
using WestCatalog = West::Domains.Catalog;

public sealed class Home
{
    public static int Fold(int amount = 83) => amount;
    public static void Mixed(int first = 83, string label = "local", bool flag = false, object? absent = null) { }
    public Home(int seed = 83) { }
    public void Plain(string text = "local") { }
}

public static class ParameterDomains
{
    private static Type Open(AssemblyLoadContext owner, string name)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image.GetType("Domains.Catalog")!;
    }

    public static int Control(int x)
    {
        var parameter = typeof(Home).GetMethod("Fold")!.GetParameters()[0];
        int flags = parameter.IsOptional && parameter.HasDefaultValue ? 1 : 0;
        if ((int)parameter.DefaultValue! == 83) flags |= 2;
        if ((int)parameter.RawDefaultValue! == 83) flags |= 4;
        if (parameter.Position == 0 && parameter.Name == "amount" && parameter.ParameterType == typeof(int)) flags |= 8;
        return flags ^ x;
    }

    public static int Imported(int x)
    {
        var local = typeof(Home).GetMethod("Fold")!;
        var left = typeof(EastCatalog).GetMethod("Fold")!;
        var right = typeof(WestCatalog).GetMethod("Fold")!;
        var a = left.GetParameters()[0];
        var b = right.GetParameters()[0];
        var c = local.GetParameters()[0];
        int flags = local.MetadataToken == left.MetadataToken && left.MetadataToken == right.MetadataToken ? 1 : 0;
        if ((int)a.DefaultValue! == -41 && (int)a.RawDefaultValue! == -41) flags |= 2;
        if ((int)b.DefaultValue! == 173 && (int)b.RawDefaultValue! == 173) flags |= 4;
        if ((int)c.DefaultValue! == 83 && (int)c.RawDefaultValue! == 83) flags |= 8;
        return flags ^ x;
    }

    public static int Isolated(int x)
    {
        var owner = new AssemblyLoadContext("isolated", true);
        var method = Open(owner, "One.dll").GetMethod("Fold")!;
        var parameter = method.GetParameters()[0];
        owner.Unload();
        GC.Collect();
        int flags = parameter.IsOptional && parameter.HasDefaultValue ? 1 : 0;
        if ((int)parameter.DefaultValue! == -41) flags |= 2;
        if ((int)parameter.RawDefaultValue! == -41) flags |= 4;
        if (parameter.Name == "amount" && parameter.Position == 0 && parameter.ParameterType == typeof(int)) flags |= 8;
        return flags ^ x;
    }

    public static int ArrayOnly(int x)
    {
        var owner = new AssemblyLoadContext("array", true);
        var args = Open(owner, "Two.dll").GetMethod("Mixed")!.GetParameters();
        owner.Unload();
        GC.Collect();
        int flags = args.Length == 4 && (int)args[0].RawDefaultValue! == 173 ? 1 : 0;
        if ((string)args[1].DefaultValue! == "é西" && (string)args[1].RawDefaultValue! == "é西") flags |= 2;
        if ((bool)args[2].DefaultValue! && (bool)args[2].RawDefaultValue!) flags |= 4;
        if (args[3].HasDefaultValue && args[3].DefaultValue == null && args[3].RawDefaultValue == null) flags |= 8;
        return flags ^ x;
    }

    public static int Constructor(int x)
    {
        var owner = new AssemblyLoadContext("ctor", true);
        var type = Open(owner, "One.dll");
        var arg = type.GetConstructor(new[] { typeof(int) })!.GetParameters()[0];
        var other = type.GetMethod("Plain")!.GetParameters()[0];
        owner.Unload();
        GC.Collect();
        int flags = arg.IsOptional && arg.Name == "seed" ? 1 : 0;
        if ((int)arg.DefaultValue! == -41 && (int)arg.RawDefaultValue! == -41) flags |= 2;
        if ((string)other.DefaultValue! == "é东") flags |= 4;
        if ((string)other.RawDefaultValue! == "é东") flags |= 8;
        return flags ^ x;
    }

    public static int Absent(int x)
    {
        var owner = new AssemblyLoadContext("none", true);
        var args = Open(owner, "Two.dll").GetMethod("Missing")!.GetParameters();
        var required = args[0];
        var extra = args[1];
        owner.Unload();
        GC.Collect();
        int flags = required.RawDefaultValue == DBNull.Value && required.DefaultValue == DBNull.Value ? 1 : 0;
        if (!required.HasDefaultValue && !required.IsOptional) flags |= 2;
        if (extra.DefaultValue == Type.Missing && extra.RawDefaultValue == Type.Missing) flags |= 4;
        if (extra.IsOptional && !extra.HasDefaultValue) flags |= 8;
        return flags ^ x;
    }

    public static int Dates(int x)
    {
        var first = new AssemblyLoadContext("dates", true);
        var second = new AssemblyLoadContext("dates", true);
        var a = Open(first, "One.dll").GetMethod("Stamp")!.GetParameters()[0];
        var b = Open(second, "Two.dll").GetMethod("Stamp")!.GetParameters()[0];
        first.Unload();
        second.Unload();
        GC.Collect();
        int flags = a.IsOptional && b.HasDefaultValue ? 1 : 0;
        if (((DateTime)a.DefaultValue!).Ticks == 638999812345678901L) flags |= 2;
        if (((DateTime)b.RawDefaultValue!).Ticks == 3155378975999999999L) flags |= 4;
        if (((DateTime)a.RawDefaultValue!).Ticks == 638999812345678901L &&
            ((DateTime)b.DefaultValue!).Ticks == 3155378975999999999L) flags |= 8;
        return flags ^ x;
    }

    public static int Prices(int x)
    {
        var first = new AssemblyLoadContext("price", true);
        var a = Open(first, "One.dll").GetMethod("Price")!.GetParameters()[0];
        var b = typeof(WestCatalog).GetMethod("Price")!.GetParameters()[0];
        first.Unload();
        GC.Collect();
        int flags = a.HasDefaultValue && b.IsOptional ? 1 : 0;
        if ((decimal)a.DefaultValue! == -19.25m && (decimal)a.RawDefaultValue! == -19.25m) flags |= 2;
        if ((decimal)b.DefaultValue! == 12.50m) flags |= 4;
        if ((decimal)b.RawDefaultValue! == 12.50m) flags |= 8;
        return flags ^ x;
    }

    public static int Siblings(int x)
    {
        var first = new AssemblyLoadContext("same", true);
        var second = new AssemblyLoadContext("same", true);
        var left = Open(first, "One.dll").GetMethod("Fold")!;
        var right = Open(second, "Two.dll").GetMethod("Fold")!;
        var a = left.GetParameters()[0];
        var b = right.GetParameters()[0];
        int flags = left.MetadataToken == right.MetadataToken && left != right ? 1 : 0;
        first.Unload();
        second.Unload();
        GC.Collect();
        if ((int)a.RawDefaultValue! == -41 && (int)b.DefaultValue! == 173) flags |= 2;
        if ((int)b.RawDefaultValue! == 173 && (int)a.DefaultValue! == -41) flags |= 4;
        if (a.Position == b.Position && a.Name == b.Name && a.ParameterType == b.ParameterType) flags |= 8;
        return flags ^ x;
    }

    public static int Values(int x)
    {
        var owner = new AssemblyLoadContext("objects", true);
        var a = Open(owner, "One.dll").GetMethod("Values")!.GetParameters();
        var b = typeof(WestCatalog).GetMethod("Values")!.GetParameters();
        owner.Unload();
        GC.Collect();
        int flags = a[0].ParameterType == typeof(object) && a[0].HasDefaultValue && b[1].IsOptional ? 1 : 0;
        if ((int)a[0].DefaultValue! == -41 && (int)b[0].RawDefaultValue! == 173) flags |= 2;
        if ((string)a[1].RawDefaultValue! == "é东" && (string)b[1].DefaultValue! == "é西") flags |= 4;
        if (!(bool)b[2].RawDefaultValue! && !(bool)a[2].DefaultValue! &&
            (long)b[3].DefaultValue! == 3155378975999999999L && (long)a[3].RawDefaultValue! == 638999812345678901L) flags |= 8;
        return flags ^ x;
    }

    public static int Reference(int x)
    {
        var owner = new AssemblyLoadContext("references", true);
        var args = Open(owner, "Two.dll").GetMethod("Reference")!.GetParameters();
        owner.Unload();
        GC.Collect();
        int flags = args[0].RawDefaultValue == DBNull.Value && args[0].DefaultValue == DBNull.Value ? 1 : 0;
        if (!args[0].HasDefaultValue && !args[0].IsOptional) flags |= 2;
        if (!args[1].HasDefaultValue && args[1].RawDefaultValue == DBNull.Value) flags |= 4;
        if (args[0].ParameterType.IsByRef && args[1].ParameterType.IsByRef && args[1].IsOut) flags |= 8;
        return flags ^ x;
    }

    public static int Cached(int x)
    {
        var owner = new AssemblyLoadContext("cache", true);
        var args = Open(owner, "One.dll").GetMethod("Missing")!.GetParameters();
        owner.Unload();
        GC.Collect();
        int flags = args[0].RawDefaultValue == DBNull.Value && args[1].RawDefaultValue == Type.Missing ? 1 : 0;
        if (args[0].DefaultValue == DBNull.Value && args[1].DefaultValue == Type.Missing) flags |= 2;
        if (!args[0].HasDefaultValue && !args[1].HasDefaultValue) flags |= 4;
        if (args[0].RawDefaultValue == DBNull.Value && args[1].RawDefaultValue == Type.Missing) flags |= 8;
        return flags ^ x;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[] {
            Control, Imported, Isolated, ArrayOnly, Constructor, Absent, Dates, Prices, Siblings, Values, Reference, Cached
        })
        {
            Console.Write("ParameterDomains\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
