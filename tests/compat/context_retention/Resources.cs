using System.Globalization;
using System.Resources;
using System.Runtime.CompilerServices;

public static partial class Retention
{
    // A Tier 0 caller can keep temporary constructor arguments live until
    // method exit. Isolate these probes from the caller and optimize them
    // immediately, then use each surviving object after the collection.
    private const MethodImplOptions Probe = MethodImplOptions.NoInlining | MethodImplOptions.AggressiveOptimization;

    // Keep the Assembly and any inner stream out of the caller's GC roots.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream OpenCatalog(bool alternate, bool wrapped)
    {
        var assembly = Load(alternate ? "Alternate.dll" : "Catalog.dll");
        var stream = assembly.GetManifestResourceStream("Neutral.bin")!;
        return wrapped ? Stream.Synchronized(new BufferedStream(stream)) : stream;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadPeer(Stream survivor, int before, bool alternate, bool wrapped)
    {
        var peer = OpenCatalog(!alternate, wrapped);
        int flags = Collect() == before + 2 ? 1 : 0;
        if (survivor.ReadByte() == (alternate ? 'R' : 'O') &&
            peer.ReadByte() == (alternate ? 'O' : 'R') &&
            peer.ReadByte() == (alternate ? 'r' : 'e')) flags |= 2;
        peer.Close();
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveStreams(int before, bool alternate, bool wrapped)
    {
        var survivor = OpenCatalog(alternate, wrapped);
        int flags = ReadPeer(survivor, before, alternate, wrapped);
        // The peer frame has gone away. Its owner must disappear even with
        // another stream of the same assembly identity and resource name.
        if (Collect() == before + 1 && survivor.ReadByte() == (alternate ? 'e' : 'r') &&
            survivor.ReadByte() == (alternate ? 'p' : 'i')) flags |= 4;
        survivor.Close();
        return flags;
    }

    public static int CrossStreams(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveStreams(before, input < 0, false));
    }

    public static int CrossWrappedStreams(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveStreams(before, input < 0, true));
    }

    [MethodImpl(Probe)]
    private static int ObserveSets(int before)
    {
        var left = new ResourceManager("Labels", Load("Catalog.dll"))
            .GetResourceSet(CultureInfo.InvariantCulture, true, true)!;
        var right = new ResourceManager("Labels", Load("Alternate.dll"))
            .GetResourceSet(CultureInfo.InvariantCulture, true, false)!;
        int flags = Collect() == before + 2 ? 1 : 0;
        if (left.GetString("Title") == "original source" && right.GetString("Title") == "替换版本乙🌍")
            flags |= 2;
        left.Close();
        if (Collect() == before + 1 && right.GetString("Title") == "替换版本乙🌍") flags |= 4;
        right.Close();
        return flags;
    }

    public static int CrossSets(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveSets(before));
    }

    [MethodImpl(Probe)]
    private static int ObserveManagers(int before)
    {
        var left = new ResourceManager("Labels", Load("Catalog.dll"));
        var right = new ResourceManager("Labels", Load("Alternate.dll"));
        int flags = Collect() == before + 2 ? 1 : 0;
        if (left.GetString("Title") == "original source" && right.GetString("Title") == "替换版本乙🌍")
            flags |= 2;
        left.ReleaseAllResources();
        if (Collect() == before + 2 && left.GetString("Title") == "original source" &&
            right.GetString("Title") == "替换版本乙🌍")
            flags |= 4;
        return flags;
    }

    public static int CrossManagers(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveManagers(before));
    }

    [MethodImpl(Probe)]
    private static int ObserveClosedSet(int before)
    {
        var set = new ResourceManager("Labels", Load("Catalog.dll"))
            .GetResourceSet(CultureInfo.InvariantCulture, true, true)!;
        int flags = Collect() == before + 1 ? 1 : 0;
        set.Close();
        if (Collect() == before) flags |= 2;
        try { set.GetString("Title"); }
        catch (ObjectDisposedException) { flags |= 4; }
        return flags;
    }

    public static int ClosedSet(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveClosedSet(before));
    }

    [MethodImpl(Probe)]
    private static int ObserveClosedReader(int before)
    {
        var reader = new ResourceReader(Open("Labels.resources"));
        var set = new ResourceSet(reader);
        int flags = Collect() == before + 1 ? 1 : 0;
        reader.Close();
        if (Collect() == before && set.GetString("Title") == "original source") flags |= 2;
        try { reader.GetResourceData("Title", out string type, out byte[] data); }
        catch (InvalidOperationException) { flags |= 4; }
        set.Close();
        return flags;
    }

    public static int ClosedReader(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveClosedReader(before));
    }

    [MethodImpl(Probe)]
    private static int ObserveBinary(int before)
    {
        var reader = new BinaryReader(Open("Neutral.bin"));
        int flags = reader.ReadByte() == 'O' ? 1 : 0;
        reader.Close();
        if (Collect() == before + 1) flags |= 2;
        try { reader.ReadByte(); }
        catch (ObjectDisposedException) { flags |= 4; }
        return flags;
    }

    public static int ClosedBinary(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveBinary(before));
    }

    [MethodImpl(Probe)]
    private static int ObserveText(int before)
    {
        var reader = new StreamReader(Open("Neutral.bin"));
        int flags = reader.Read() == 'O' ? 1 : 0;
        reader.Close();
        if (Collect() == before + 1) flags |= 2;
        try { reader.Read(); }
        catch (ObjectDisposedException) { flags |= 4; }
        return flags;
    }

    public static int ClosedText(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveText(before));
    }
}
