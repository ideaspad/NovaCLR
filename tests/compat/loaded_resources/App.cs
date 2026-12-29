using System.Reflection;
using System.Resources;
using System.Runtime.Loader;

namespace Loaded;

public static class App
{
    private const string EntryFull = "App, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Full = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Lower = "Catalog, Version=1.9.9.9, Culture=neutral, PublicKeyToken=null";
    private const string Framework = ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";

#if !DYNAMIC_ONLY
    public static int Direct(int value) => Catalog.Read(value);
#endif

    public static int Entry(int value)
    {
        var local = new ResourceManager("Labels", Assembly.GetExecutingAssembly());
        return value ^ local.GetString("Title")!.Length;
    }

    public static int Simple(int value)
    {
        try
        {
            var peer = Assembly.Load("Catalog");
            return value ^ new ResourceManager("Labels", peer).GetString("Title")!.Length;
        }
        catch (FileNotFoundException) { return value ^ -11; }
    }

    public static int Context(int value)
    {
        try
        {
            var peer = AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName("Catalog"));
            var labels = new ResourceManager("Labels", peer);
            string title = labels.GetString("Title")!;
            labels.ReleaseAllResources();
            return value ^ (title.Length << 8) ^ labels.GetString("Title")!.Length ^
                   (labels.GetString("Missing") == null ? 1024 : 0);
        }
        catch (FileNotFoundException) { return value ^ -12; }
    }

    public static int Exact(int value)
    {
        try
        {
            var peer = Assembly.Load(Full);
            return value ^ new ResourceManager("Labels", peer).GetString("Title")!.Length;
        }
        catch (FileNotFoundException) { return value ^ -13; }
    }

    public static int Identity(int value)
    {
        try
        {
            var peer = Assembly.Load("Catalog");
            var second = AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(Full));
            return value ^ (peer == second ? 4 : 0)
                   ^ (peer != Assembly.GetExecutingAssembly() ? 8 : 0)
                   ^ (AssemblyLoadContext.GetLoadContext(peer) == AssemblyLoadContext.Default ? 16 : 0)
                   ^ (peer.FullName == Full ? 32 : 0);
        }
        catch (FileNotFoundException) { return value ^ -14; }
    }

    public static int EntryReferences(int value)
    {
        var entry = Assembly.GetExecutingAssembly();
        var names = entry.GetReferencedAssemblies();
        int flags = names.Length << 8;
        foreach (var name in names)
        {
            if (name.Name == "System.Runtime" && name.FullName == "System.Runtime" + Framework) flags |= 1;
            if (name.Name == "System.Runtime.Loader" && name.FullName == "System.Runtime.Loader" + Framework)
                flags |= 2;
            if (name.Name == "Catalog" && name.FullName == Full) flags |= 4;
        }
        var actual = entry.GetName();
        if (actual.Name == "App" && actual.FullName == EntryFull && entry.FullName == EntryFull) flags |= 8;
        return value ^ flags;
    }

    public static int References(int value)
    {
        try
        {
            var peer = Assembly.Load("Catalog");
            var declared = Assembly.GetExecutingAssembly().GetReferencedAssemblies();
            var names = peer.GetReferencedAssemblies();
            var actual = peer.GetName();
            int flags = names.Length << 8;
            foreach (var name in names)
            {
                if (name.Name == "System.Runtime" && name.FullName == "System.Runtime" + Framework) flags |= 1;
                if (name.Name == "System.Console" && name.FullName == "System.Console" + Framework) flags |= 2;
            }
            if (actual.Name == "Catalog") flags |= 4;
            if (actual.FullName == Full) flags |= 8;
            if (actual.FullName == Lower) flags |= 16;
            if (actual.FullName == peer.FullName) flags |= 32;
            foreach (var name in declared)
                if (name.Name == actual.Name && name.FullName == actual.FullName) flags |= 64;
            return value ^ flags;
        }
        catch (FileNotFoundException) { return value ^ -15; }
    }

    public static int EntryStream(int value)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Neutral.bin")!;
        int result = stream.ReadByte() ^ ((int)stream.Length << 8);
        if (stream.CanRead && stream.CanSeek && !stream.CanWrite) result |= 1 << 16;
        if (stream.Position == 1) result |= 1 << 17;
        stream.Position = stream.Length;
        if (stream.ReadByte() == -1) result |= 1 << 18;
        stream.Close();
        if (!stream.CanRead) result |= 1 << 19;
        return value ^ result;
    }

    public static int StreamNames(int value)
    {
        var owner = Assembly.GetExecutingAssembly();
        int flags = 0;
        if (owner.GetManifestResourceStream("neutral.bin") == null) flags |= 1;
        if (owner.GetManifestResourceStream("Unknown.bin") == null) flags |= 2;
        try
        {
            if (owner.GetManifestResourceStream("") == null) flags |= 4;
        }
        catch (ArgumentException) { flags |= 8; }
        try { owner.GetManifestResourceStream(null!); }
        catch (ArgumentNullException) { flags |= 16; }
        return value ^ flags;
    }

    public static int PeerStream(int value)
    {
        try
        {
            var peer = Assembly.Load("Catalog");
            var a = peer.GetManifestResourceStream("Neutral.bin")!;
            var b = peer.GetManifestResourceStream("Neutral.bin")!;
            int result = a.ReadByte() ^ (a.ReadByte() << 8);
            if (b.Position == 0 && a.Position == 2) result |= 1 << 16;
            if (a.CanRead && a.CanSeek && !a.CanWrite) result |= 1 << 17;
            try { a.WriteByte(0); }
            catch (NotSupportedException) { result |= 1 << 18; }
            a.Close();
            if (b.ReadByte() == (result & 255)) result |= 1 << 19;
            b.Position = b.Length;
            if (b.ReadByte() == -1) result |= 1 << 20;
            b.Close();
            return value ^ result;
        }
        catch (FileNotFoundException) { return value ^ -16; }
    }

    public static int PeerManifest(int value)
    {
        try
        {
            var entry = Assembly.GetExecutingAssembly().GetManifestResourceNames();
            var peer = Assembly.Load("Catalog");
            var names = peer.GetManifestResourceNames();
            int result = names.Length;
            foreach (string name in names)
            {
                result *= 8;
                if (name == "Labels.resources") result |= 1;
                if (name == "Neutral.bin") result |= 2;
                if (name == "Unused.resources") result |= 3;
                if (name == "Catalog.bin") result |= 4;
            }
            string first = names[0];
            names[0] = "changed";
            if (peer.GetManifestResourceNames()[0] == first) result |= 1 << 16;
            if (entry.Length == 2 && entry[0] == "Labels.resources" && entry[1] == "Neutral.bin")
                result |= 1 << 17;
            return value ^ result;
        }
        catch (FileNotFoundException) { return value ^ -17; }
    }
}
