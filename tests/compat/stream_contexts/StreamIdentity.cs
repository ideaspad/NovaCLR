using System;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Resources;
using System.Runtime.Loader;

namespace Warehouse.Locale
{
    public class Tags { public class Item { } }
}

namespace Warehouse.Other
{
    public class Tags { public class Item { } }
}

public static class StreamIdentity
{
    private static Stream Local(string name)
        => Assembly.GetExecutingAssembly().GetManifestResourceStream(name);

    private static Stream Private(string name)
    {
        var owner = new AssemblyLoadContext("assets", true);
        try
        {
            using Stream input = Local(name);
            var assembly = owner.LoadFromStream(input);
            return assembly.GetManifestResourceStream("Neutral.bin");
        }
        finally { owner.Unload(); }
    }

    private static int Shape(Stream value)
    {
        var type = value.GetType();
        int flags = type.Name == "ManifestResourceStream" ? 1 : 0;
        if (type.Namespace == "System.Reflection") flags |= 2;
        if (type.FullName == "System.Reflection.RuntimeAssembly+ManifestResourceStream") flags |= 4;
        if (type.IsClass && type.IsNested && !type.IsVisible && type.IsSealed) flags |= 8;
        if (type.BaseType.FullName == "System.IO.UnmanagedMemoryStream") flags |= 16;
        if (type.DeclaringType.FullName == "System.Reflection.RuntimeAssembly") flags |= 32;
        if (type.BaseType.BaseType.FullName == "System.IO.Stream") flags |= 64;
        return flags;
    }

    public static int LocalStream(int x)
    {
        using var data = Local("Fr.dll");
        return Shape(data) ^ x;
    }

    public static int LocalName(int x)
    {
        using var data = Local("De.dll");
        return (data.GetType().Name == "ManifestResourceStream" ? 1 : 0) ^ x;
    }

    public static int CrossImage(int x)
    {
        using var first = Private("Fr.dll");
        using var second = Private("De.dll");
        GC.Collect();
        int flags = first.GetType() == second.GetType() ? 1 : 0;
        if (first.ReadByte() == 42 && second.ReadByte() == 27) flags |= 2;
        if (Shape(first) == 127 && Shape(second) == 127) flags |= 4;
        first.Dispose();
        if (first.GetType() == second.GetType() && !first.CanRead && second.CanRead) flags |= 8;
        return flags ^ x;
    }

    public static int Wrappers(int x)
    {
        using var first = Local("FrCa.dll");
        using var stream = Stream.Synchronized(first);
        using var plain = new MemoryStream();
        int flags = stream.GetType().FullName == "System.IO.Stream+SyncStream" ? 1 : 0;
        if (stream.GetType() != first.GetType() && Stream.Synchronized(stream).GetType() == stream.GetType())
            flags |= 2;
        if (Stream.Null.GetType().FullName == "System.IO.Stream+NullStream") flags |= 4;
        if (plain.GetType().FullName == "System.IO.MemoryStream" && plain.GetType() != first.GetType())
            flags |= 8;
        if (plain.GetType().BaseType == stream.GetType().BaseType &&
            stream.GetType().BaseType == Stream.Null.GetType().BaseType) flags |= 16;
        return flags ^ x;
    }

    public static int CompareTypes(int x)
    {
        using var data = Local("Neutral.dll");
        using var memory = new MemoryStream();
        var type = data.GetType();
        int flags = type.BaseType == typeof(UnmanagedMemoryStream) ? 1 : 0;
        if (typeof(Stream).IsAssignableFrom(type)) flags |= 2;
        if (memory.GetType() == typeof(MemoryStream)) flags |= 4;
        if (type != typeof(MemoryStream) && !typeof(MemoryStream).IsAssignableFrom(type)) flags |= 8;
        if (type.IsSubclassOf(typeof(Stream)) && type.IsAssignableTo(typeof(UnmanagedMemoryStream))) flags |= 16;
        return flags ^ x;
    }

    public static int HandleRelations(int x)
    {
        var stream = typeof(Stream);
        var memory = typeof(MemoryStream);
        var unmanaged = typeof(UnmanagedMemoryStream);
        int flags = memory.BaseType == stream && unmanaged.BaseType == stream ? 1 : 0;
        if (!memory.IsAssignableFrom(typeof(object)) && !stream.IsAssignableFrom(typeof(string))) flags |= 2;
        if (stream.IsAssignableFrom(memory) && unmanaged.IsAssignableTo(stream)) flags |= 4;
        if (!stream.IsSubclassOf(unmanaged) && !unmanaged.IsAssignableFrom(memory)) flags |= 8;
        if (memory != typeof(Warehouse.Other.Tags.Item) && memory.IsPublic && stream.IsAbstract) flags |= 16;
        if (memory.Assembly == unmanaged.Assembly && unmanaged.Assembly == stream.Assembly) flags |= 32;
        return flags ^ x;
    }

    public static int AssemblyOfStream(int x)
    {
        using var data = Private("De.dll");
        var type = data.GetType();
        int flags = type.Assembly.GetName().Name == "System.Private.CoreLib" ? 1 : 0;
        if (type.Assembly == type.BaseType.Assembly && type.Assembly != Assembly.GetExecutingAssembly())
            flags |= 2;
        if (type.Assembly == Assembly.GetAssembly(type)) flags |= 4;
        if (!type.IsCollectible && !type.Assembly.IsCollectible) flags |= 8;
        return flags ^ x;
    }

    public static int CoreSources(int x)
    {
        using var data = Local("Fr.dll");
        using var sync = Stream.Synchronized(data);
        var direct = new ResourceManager(typeof(Stream));
        var nested = new ResourceManager(data.GetType());
        var wrapper = new ResourceManager(sync.GetType());
        var empty = new ResourceManager(Stream.Null.GetType());
        var local = new ResourceManager(typeof(Warehouse.Locale.Tags.Item));
        int flags = direct.BaseName == "System.IO.Stream" ? 1 : 0;
        if (nested.BaseName == "System.Reflection.ManifestResourceStream") flags |= 2;
        if (wrapper.BaseName == "System.IO.SyncStream" && empty.BaseName == "System.IO.NullStream") flags |= 4;
        if (local.BaseName == "Warehouse.Locale.Item") flags |= 8;
        if (typeof(Stream).Assembly == data.GetType().Assembly && data.GetType().Assembly != typeof(StreamIdentity).Assembly)
            flags |= 16;
        return flags ^ x;
    }

    public static int FromNamespace(int x)
    {
        var name = typeof(Warehouse.Locale.Tags.Item).Namespace + ".Label.bin";
        using var direct = Local(name);
        var otherName = typeof(Warehouse.Other.Tags.Item).Namespace + ".Label.bin";
        using var other = Local(otherName);
        int flags = direct.ReadByte() == 81 && other.ReadByte() == 82 ? 1 : 0;
        if (typeof(StreamIdentity).Namespace == null && Local("Label.bin") == null) flags |= 2;
        if (direct.GetType() == other.GetType()) flags |= 4;
        return flags ^ x;
    }

    public static int Missing(int x)
    {
        var missing = Local("fr.dll");
        try { missing.GetType(); }
        catch (NullReferenceException) { return x ^ 1; }
        return x;
    }

    public static int Metadata(int x)
    {
        using var data = Private("FrCa.dll");
        var stream = data.GetType();
        var type = typeof(UnmanagedMemoryStream);
        using var peer = Local("De.dll");
        int flags = stream.MetadataToken == peer.GetType().MetadataToken ? 1 : 0;
        if (stream.MetadataToken != type.MetadataToken && (stream.MetadataToken >> 24) == 2) flags |= 2;
        if (stream.IsNestedPrivate && !stream.IsPublic && !stream.IsValueType &&
            stream.IsTypeDefinition && !stream.ContainsGenericParameters) flags |= 4;
        if (stream.DeclaringType.Namespace == "System.Reflection" &&
            stream.BaseType.Namespace == "System.IO") flags |= 8;
        if (stream.AssemblyQualifiedName == stream.FullName + ", " + stream.Assembly.FullName) flags |= 16;
        if (stream.BaseType == type && !stream.Equals(typeof(UnmanagedMemoryStream))) flags |= 32;
        if (!stream.IsSubclassOf(stream) && stream.IsAssignableFrom(stream)) flags |= 64;
        if (stream.IsSubclassOf(typeof(object)) && typeof(object).IsAssignableFrom(stream)) flags |= 128;
        return flags ^ x;
    }

    public static int OwnerIdentity(int x)
    {
        using var fr = Local("Fr.dll");
        var owner = new AssemblyLoadContext("tags", true);
        try
        {
            var target = owner.LoadFromStream(fr);
            var assembly = fr.GetType().Assembly;
            int flags = AssemblyLoadContext.GetLoadContext(assembly) == AssemblyLoadContext.Default ? 1 : 0;
            if (assembly == Assembly.Load(assembly.GetName())) flags |= 2;
            if (assembly != target && assembly != Assembly.GetExecutingAssembly()) flags |= 4;
            if (owner.LoadFromAssemblyName(new AssemblyName("Probe.resources, Culture=fr")) == target) flags |= 8;
            using var payload = target.GetManifestResourceStream("Neutral.bin");
            if (payload.GetType() == fr.GetType() && payload.GetType().Assembly == assembly) flags |= 16;
            return flags ^ x;
        }
        finally { owner.Unload(); }
    }

    public static int BoundaryNames(int x)
    {
        using var first = Local("Warehouse.Locale.Label.bin\0ignored");
        using var other = Local("Warehouse.Locale.label.bin");
        int flags = first != null && first.ReadByte() == 81 ? 1 : 0;
        try { Local("\0Warehouse.Locale.Label.bin"); }
        catch (ArgumentException ex)
        {
            flags |= 2;
            if (ex.ParamName == null) flags |= 64;
        }
        if (other == null) flags |= 4;
        if (Local("Warehouse.Locale.Label.bin ") == null) flags |= 8;
        using var unicode = Local("Warehouse.Locale.标记.é");
        if (unicode != null && unicode.ReadByte() == 81) flags |= 16;
        if (Local("Warehouse.Locale.标记.e\u0301") == null) flags |= 32;
        return flags ^ x;
    }

    public static int CrossCulture(int x)
    {
        using var fr = Local("Fr.dll");
        using var de = Local("De.dll");
        using var ca = Local("FrCa.dll");
        var owner = new AssemblyLoadContext("regions", true);
        try
        {
            var french = owner.LoadFromStream(fr);
            var german = owner.LoadFromStream(de);
            var canadian = owner.LoadFromStream(ca);
            var first = owner.LoadFromAssemblyName(new AssemblyName("Probe.resources, Culture=FR-ca"));
            var second = owner.LoadFromAssemblyName(new AssemblyName("Probe.resources, Culture=fr"));
            var third = owner.LoadFromAssemblyName(new AssemblyName("Probe.resources, Culture=DE"));
            int flags = first == canadian && second == french && third == german ? 1 : 0;
            var names = first.GetManifestResourceNames();
            if (names.Length == 1 && names[0] == "Neutral.bin") flags |= 2;
            using var one = first.GetManifestResourceStream(names[0] + "\0fr");
            using var two = second.GetManifestResourceStream(names[0]);
            using var three = third.GetManifestResourceStream(names[0]);
            if (one != null && one.ReadByte() == 75 && two.ReadByte() == 42 && three.ReadByte() == 27) flags |= 4;
            if (one != null && one.GetType() == two.GetType() && two.GetType() == three.GetType()) flags |= 8;
            if (two.GetType().Assembly != second && two.GetType().Assembly == typeof(Stream).Assembly) flags |= 16;
            names[0] = "neutral.bin";
            if (first.GetManifestResourceStream(names[0]) == null &&
                first.GetManifestResourceNames()[0] == "Neutral.bin") flags |= 32;
            return flags ^ x;
        }
        finally { owner.Unload(); }
    }

    public static int ArchiveEntry(int x)
    {
        using var memory = new MemoryStream();
        using var zip = new ZipArchive(memory, ZipArchiveMode.Create, true);
        using var file = zip.CreateEntry("probe").Open();
        return (file.GetType() == memory.GetType() ? 0 : 1) ^ x;
    }

    private static int events;

    private static Assembly OnMissing(object sender, ResolveEventArgs args)
    {
        if (args.RequestingAssembly.GetName().CultureName == "fr") events |= 1;
        if (args.Name == "Warehouse.Locale.Label.bin") events |= 2;
        if (args.Name == "Warehouse.Locale.Label.bin\0ignored") events |= 4;
        if (args.Name == null || args.Name == "") events |= 8;
        if (args.Name == "Warehouse.Locale.标记.\ufffd") events |= 128;
        if (args.Name == "Warehouse.Locale.标记.\ud800") events |= 256;
        return Assembly.GetExecutingAssembly();
    }

    public static int ResolveNames(int x)
    {
        using var fr = Local("Fr.dll");
        var owner = new AssemblyLoadContext("resolve", true);
        var handler = new ResolveEventHandler(OnMissing);
        events = 0;
        var target = owner.LoadFromStream(fr);
        AppDomain.CurrentDomain.ResourceResolve += handler;
        try
        {
            using var data = target.GetManifestResourceStream("Warehouse.Locale.Label.bin\0ignored");
            if (data != null && data.ReadByte() == 81) events |= 16;
            if (data != null && data.GetType() == fr.GetType()) events |= 32;
            try { target.GetManifestResourceStream("\0"); }
            catch (ArgumentException ex) { if (ex.ParamName == null) events |= 64; }
            using var unicode = target.GetManifestResourceStream("Warehouse.Locale.标记.\ud800");
            if (unicode != null && unicode.ReadByte() == 81) events |= 512;
            return events ^ x;
        }
        finally
        {
            AppDomain.CurrentDomain.ResourceResolve -= handler;
            owner.Unload();
        }
    }

    public static int EmptyNames(int x)
    {
        int flags = 0;
        try { Local(""); }
        catch (ArgumentException ex)
        {
            flags |= 1;
            if (ex.ParamName == null) flags |= 2;
            if (ex.ParamName == "name") flags |= 4;
        }
        try { Local(null); }
        catch (ArgumentNullException ex)
        {
            flags |= 8;
            if (ex.ParamName == null) flags |= 16;
            if (ex.ParamName == "name") flags |= 32;
        }
        try { Local("\0name"); }
        catch (ArgumentException ex) { if (ex.ParamName == null) flags |= 64; }
        return flags ^ x;
    }

    public static int UnicodeNames(int x)
    {
        using var exact = Local("Warehouse.Locale.标记.\ufffd");
        int flags = exact != null && exact.ReadByte() == 81 ? 1 : 0;
        try
        {
            using var upper = Local("Warehouse.Locale.标记.\ud800");
            if (upper != null && upper.ReadByte() == 81) flags |= 2;
            if (upper == null) flags |= 4;
        }
        catch (ArgumentException) { flags |= 8; }
        try
        {
            using var lower = Local("Warehouse.Locale.标记.\udc00");
            if (lower != null && lower.ReadByte() == 81) flags |= 16;
            if (lower == null) flags |= 32;
        }
        catch (ArgumentException) { flags |= 64; }
        return flags ^ x;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamIdentity\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(LocalName), LocalName);
        Write(nameof(LocalStream), LocalStream);
        Write(nameof(CrossImage), CrossImage);
        Write(nameof(Wrappers), Wrappers);
        Write(nameof(CompareTypes), CompareTypes);
        Write(nameof(HandleRelations), HandleRelations);
        Write(nameof(AssemblyOfStream), AssemblyOfStream);
        Write(nameof(CoreSources), CoreSources);
        Write(nameof(FromNamespace), FromNamespace);
        Write(nameof(Missing), Missing);
        Write(nameof(Metadata), Metadata);
        Write(nameof(OwnerIdentity), OwnerIdentity);
        Write(nameof(BoundaryNames), BoundaryNames);
        Write(nameof(CrossCulture), CrossCulture);
        Write(nameof(ResolveNames), ResolveNames);
        Write(nameof(EmptyNames), EmptyNames);
        Write(nameof(UnicodeNames), UnicodeNames);
        Write(nameof(ArchiveEntry), ArchiveEntry);
    }
}
