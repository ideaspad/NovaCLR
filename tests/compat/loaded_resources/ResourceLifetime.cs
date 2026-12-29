using System.Collections.Specialized;
using System.Globalization;
using System.Reflection;
using System.Resources;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static partial class ResourceLifetime
{
    private const string Identity = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var assembly in AppDomain.CurrentDomain.GetAssemblies())
            if (assembly.FullName == Identity) ++count;
        return count;
    }

    private static int Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return Count();
    }

    // Feed a manifest stream to the real LoadFromStream API. Returning from
    // this frame removes the owner's local AssemblyLoadContext reference.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly ReleaseOwner()
    {
        var owner = new AssemblyLoadContext("catalog", true);
        var input = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        var assembly = owner.LoadFromStream(input);
        input.Close();
        owner.Unload();
        return assembly;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream Open(string name) => ReleaseOwner().GetManifestResourceStream(name)!;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadData(int before)
    {
        var reader = new ResourceReader(Open("Labels.resources"));
        int flags = Collect() == before + 1 ? 1 : 0;
        reader.GetResourceData("Title", out string type, out byte[] data);
        if (type == "ResourceTypeCode.String" && data.Length > 1 && data[0] == data.Length - 1) flags |= 2;
        reader.Close();
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadSet(int before, int kind)
    {
        ResourceSet set;
        if (kind == 0) set = new ResourceSet(Open("Labels.resources"));
        else if (kind == 1) set = new ResourceSet(new ResourceReader(Open("Labels.resources")));
        else set = new ResourceManager("Labels", ReleaseOwner())
            .GetResourceSet(CultureInfo.InvariantCulture, true, true)!;
        int flags = Collect() == before + 1 ? 1 : 0;
        if (set.GetString("Title")!.Length == 15) flags |= 2;
        set.Close();
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBuffered(int before, bool synchronized)
    {
        Stream reader = new BufferedStream(Open("Neutral.bin"));
        if (synchronized) reader = Stream.Synchronized(reader);
        int flags = Collect() == before + 1 ? 1 : 0;
        if (reader.ReadByte() == 'O') flags |= 2;
        reader.Close();
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBinary(int before)
    {
        var reader = new BinaryReader(Open("Neutral.bin"));
        int flags = Collect() == before + 1 ? 1 : 0;
        if (reader.ReadByte() == 'O') flags |= 2;
        reader.Close();
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadText(int before)
    {
        var reader = new StreamReader(Open("Neutral.bin"));
        int flags = Collect() == before + 1 ? 1 : 0;
        if (reader.Read() == 'O') flags |= 2;
        reader.Close();
        return flags;
    }

    private static int Finish(int value, int before, int flags)
    {
        if (Collect() == before) flags |= 4;
        return value ^ flags;
    }

    public static int Reader(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadData(before));
    }

    public static int Set(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadSet(before, 0));
    }

    public static int SetFromReader(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadSet(before, 1));
    }

    public static int SetFromManager(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadSet(before, 2));
    }

    public static int Buffered(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadBuffered(before, false));
    }

    public static int Synchronized(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadBuffered(before, true));
    }

    public static int Binary(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadBinary(before));
    }

    public static int Text(int value)
    {
        int before = Collect();
        return Finish(value, before, ReadText(before));
    }

    public static int Header(int value)
    {
        int before = Collect();
        // A live name/value collection must not keep a dropped binary reader
        // alive even when both are the first record in their respective stores.
        var names = new NameValueCollection();
        names.Add("Name", "Value");
        int flags = ReadBinary(before);
        if (Collect() == before && names["Name"] == "Value") flags |= 4;
        return value ^ flags;
    }

    private static void Write(string name, Func<int, int> method)
    {
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("ResourceLifetime\t" + name + "\t" +
            string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Reader), Reader);
        Write(nameof(Set), Set);
        Write(nameof(SetFromReader), SetFromReader);
        Write(nameof(SetFromManager), SetFromManager);
        Write(nameof(Buffered), Buffered);
        Write(nameof(Synchronized), Synchronized);
        Write(nameof(Binary), Binary);
        Write(nameof(Text), Text);
        Write(nameof(Header), Header);
        Write(nameof(ResolveMissing), ResolveMissing);
        Write(nameof(ResolveDefault), ResolveDefault);
        Write(nameof(ResolveCollectible), ResolveCollectible);
        Write(nameof(ResolveRequester), ResolveRequester);
        Write(nameof(ResolveOnce), ResolveOnce);
        Write(nameof(ResolveNested), ResolveNested);
        Write(nameof(ResolveSnapshot), ResolveSnapshot);
        Write(nameof(ResolveManager), ResolveManager);
        Write(nameof(ResolveSet), ResolveSet);
    }
}
