using System;
using System.Reflection;
using System.Runtime.Loader;

[assembly: AssemblyVersion("4.8.15.16")]

public static class AssemblyCases
{
    private static int Encode(AssemblyName name)
    {
        string? culture = name.CultureName;
        int tag = culture == null ? 1 : culture.Length == 0 ? 2 :
                  culture == "fr-FR" ? 3 : culture == "en-US" ? 4 : 5;
        Version? version = name.Version;
        if (version == null) return tag * 17;
        return unchecked((((tag * 31 + version.Major) * 31 + version.Minor) * 31 + version.Build) * 31
                         + version.Revision);
    }

    public static int Parsed(int seed)
    {
        if (seed == 0) return Encode(new AssemblyName());
        if (seed == 1) return Encode(new AssemblyName("Unit, Version=1.2, Culture=en-US"));
        if (seed == -1) return Encode(new AssemblyName("Unit, Version=1.2.3, Culture=fr-FR"));
        if (seed < 0) return Encode(new AssemblyName("Unit, Culture=neutral"));
        return Encode(new AssemblyName("Unit, Version=1.2.3.4"));
    }

    public static int Definition(int seed)
    {
        Assembly self = Assembly.GetExecutingAssembly();
        int code = Encode(self.GetName());
        foreach (var reference in self.GetReferencedAssemblies())
            if (reference.Name == "System.Runtime")
                code ^= Encode(reference) << 1;
        return seed ^ code;
    }

    public static int Streams(int seed)
    {
        Assembly owner = Assembly.GetExecutingAssembly();
        var a = owner.GetManifestResourceStream("marker.bin")!;
        var b = owner.GetManifestResourceStream("marker.bin")!;
        a.Position = seed & 3;
        int hash = a.ReadByte() | (b.ReadByte() << 8);
        a.Close();
        hash |= b.ReadByte() << 16;
        b.Position = b.Length;
        if (b.ReadByte() == -1) hash |= 1 << 24;
        if (b.CanRead && b.CanSeek && !b.CanWrite) hash |= 1 << 25;
        b.Close();
        return hash;
    }

    public static int Missing(int seed)
    {
        Assembly owner = Assembly.GetExecutingAssembly();
        int flags = owner.GetManifestResourceStream("Marker.bin") == null ? 1 : 0;
        if (owner.GetManifestResourceStream("absent.bin") == null) flags |= 2;
        try { owner.GetManifestResourceStream(""); }
        catch (ArgumentException) { flags |= 4; }
        try { owner.GetManifestResourceStream(null!); }
        catch (ArgumentNullException) { flags |= 8; }
        return flags ^ seed;
    }

    private static Assembly Open(AssemblyLoadContext owner, string key)
    {
        Assembly self = Assembly.GetExecutingAssembly();
        var input = self.GetManifestResourceStream(key)!;
        Assembly loaded = owner.LoadFromStream(input);
        input.Close();
        return loaded;
    }

    public static int Isolated(int seed)
    {
        var left = new AssemblyLoadContext("first", true);
        var right = new AssemblyLoadContext("second", true);
        Assembly a = Open(left, seed < 0 ? "high.dll" : "low.dll");
        Assembly b = Open(right, seed < 0 ? "low.dll" : "high.dll");
        int hash = Encode(a.GetName()) ^ (Encode(b.GetName()) << 5);
        if (a.Location == "") hash ^= 1 << 23;
        if (b.Location == "") hash ^= 1 << 24;
        var first = a.GetManifestResourceStream("marker.bin")!;
        var second = b.GetManifestResourceStream("marker.bin")!;
        hash ^= first.ReadByte() | (second.ReadByte() << 8);
        if (a.GetName().Name == b.GetName().Name && a != b) hash ^= 1 << 27;
        first.Close();
        second.Close();
        left.Unload();
        right.Unload();
        return hash ^ seed;
    }

    public static int Released(int seed)
    {
        var owner = new AssemblyLoadContext("released", true);
        Assembly image = Open(owner, (seed & 1) == 0 ? "high.dll" : "low.dll");
        string before = image.Location;
        owner.Unload();
        GC.Collect();
        int code = Encode(image.GetName());
        if (before == "" && image.Location == before) code ^= 1 << 25;
        var stream = image.GetManifestResourceStream("marker.bin")!;
        stream.Position = seed & 3;
        GC.Collect();
        code ^= stream.ReadByte() << 9;
        stream.Close();
        return code ^ seed;
    }

    // This valid MemberRef is deliberately absent from the executed control flow.
    // An IL scan alone must never credit the (Type, string) overload.
    private static int Unexecuted(Assembly owner, Type type) =>
        owner.GetManifestResourceStream(type, "marker.bin") == null ? 0 : 1;
}
