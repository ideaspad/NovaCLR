using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class StreamCases
{
    private const string IdentityText = "StreamPayload, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static int notifications;

    private static byte[] Left()
    {
        /*LEFT*/
    }

    private static byte[] Right()
    {
        /*RIGHT*/
    }

    private static byte[] Prefixed()
    {
        /*PREFIXED*/
    }

    public static int ReadInput(int x)
    {
        var stream = new MemoryStream(Prefixed());
        stream.Position = 9;
        int flags = 0;
        if (stream.ReadByte() == 77) flags |= 1;
        if (stream.ReadByte() == 90) flags |= 2;
        if (stream.Position == 11) flags |= 4;
        return x ^ flags;
    }

    public static int Basic(int x)
    {
        var owner = new AssemblyLoadContext("basic", true);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        int flags = assembly != null ? 1 : 0;
        owner.Unload();
        return x ^ flags;
    }

    public static int Position(int x)
    {
        var owner = new AssemblyLoadContext("offset", true);
        var stream = new MemoryStream(Prefixed());
        stream.Position = 9;
        var assembly = owner.LoadFromStream(stream);
        int flags = 0;
        if (stream.CanRead) flags |= 1;
        if (stream.Position == stream.Length) flags |= 2;
        if (assembly.FullName == IdentityText) flags |= 4;
        owner.Unload();
        return x ^ flags;
    }

    public static int Identity(int x)
    {
        var owner = new AssemblyLoadContext("identity", true);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        int flags = 0;
        if (assembly.FullName == IdentityText) flags |= 1;
        if (assembly.IsCollectible) flags |= 2;
        if (!assembly.IsDynamic) flags |= 4;
        if (assembly.Location == "") flags |= 8;
        if (AssemblyLoadContext.GetLoadContext(assembly) == owner) flags |= 16;
        owner.Unload();
        return x ^ flags;
    }

    private static int Pair(int x, bool same)
    {
        var left = new AssemblyLoadContext("left", true);
        var right = new AssemblyLoadContext("right", true);
        var first = Left();
        var a = left.LoadFromStream(new MemoryStream(first));
        var b = right.LoadFromStream(new MemoryStream(same ? first : Right()));
        int flags = 0;
        if (a != b && a.FullName == b.FullName) flags |= 1;
        if (AssemblyLoadContext.GetLoadContext(a) == left) flags |= 2;
        if (AssemblyLoadContext.GetLoadContext(b) == right) flags |= 4;
        if (left.Assemblies.Contains(a) && !left.Assemblies.Contains(b)) flags |= 8;
        if (right.Assemblies.Contains(b) && !right.Assemblies.Contains(a)) flags |= 16;
        if (left.Assemblies.ToArray().Length == 1) flags |= 32;
        left.Unload();
        if (right.Assemblies.ToArray().Length == 1 && right.Assemblies.Contains(b)) flags |= 64;
        right.Unload();
        return x ^ flags;
    }

    public static int SameBytes(int x) => Pair(x, true);
    public static int DifferentBytes(int x) => Pair(x, false);

    public static int Reuse(int x)
    {
        var owner = new AssemblyLoadContext("repeat", true);
        var original = owner.LoadFromStream(new MemoryStream(Left()));
        int flags = 0;
        if (owner.LoadFromStream(new MemoryStream(Left())) == original) flags |= 1;
        try { owner.LoadFromStream(new MemoryStream(Right())); }
        catch (FileLoadException) { flags |= 2; }
        if (owner.Assemblies.ToArray().Length == 1) flags |= 4;
        if (owner.LoadFromStream(new MemoryStream(Left())) == original) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int ByName(int x)
    {
        var owner = new AssemblyLoadContext("by-name", true);
        var a = owner.LoadFromStream(new MemoryStream(Left()));
        int flags = 0;
        if (owner.LoadFromAssemblyName(new AssemblyName("StreamPayload")) == a) flags |= 1;
        if (owner.LoadFromAssemblyName(new AssemblyName(IdentityText)) == a) flags |= 2;
        if (owner.Assemblies.ToArray().Length == 1) flags |= 4;
        owner.Unload();
        return x ^ flags;
    }

    public static int Resources(int x)
    {
        var left = new AssemblyLoadContext("resource-a", true);
        var right = new AssemblyLoadContext("resource-b", true);
        var first = Left();
        var second = Right();
        var a = left.LoadFromStream(new MemoryStream(first));
        var b = right.LoadFromStream(new MemoryStream(second));
        first[0] = 0;
        second[0] = 0;
        var one = a.GetManifestResourceStream("Neutral.bin");
        var two = b.GetManifestResourceStream("Neutral.bin");
        int flags = 0;
        if (one.ReadByte() == 0x23 && two.ReadByte() == 0x6a) flags |= 1;
        if (one.ReadByte() == 0x98 && two.ReadByte() == 0x47) flags |= 2;
        if (one.ReadByte() == 0xe4 && two.ReadByte() == 0x9a) flags |= 4;
        if (one.ReadByte() == -1 && two.ReadByte() == -1) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    private static void Observe(AssemblyLoadContext owner)
    {
        if (owner.Name == "events") ++notifications;
    }

    public static int Unloading(int x)
    {
        notifications = 0;
        var owner = new AssemblyLoadContext("events", true);
        owner.Unloading += new Action<AssemblyLoadContext>(Observe);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        int flags = 0;
        if (notifications == 0) flags |= 1;
        owner.Unload();
        owner.Unload();
        if (notifications == 1) flags |= 2;
        if (AssemblyLoadContext.GetLoadContext(assembly) == owner) flags |= 4;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CountPayloads()
    {
        var all = AppDomain.CurrentDomain.GetAssemblies();
        int count = 0;
        for (int i = 0; i < all.Length; ++i)
            if (all[i].FullName == IdentityText) ++count;
        return count;
    }

    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly ReleaseOwner()
    {
        var owner = new AssemblyLoadContext("lifetime", true);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        owner.Unload();
        return assembly;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int RetainAssembly(int before)
    {
        var retained = ReleaseOwner();
        Collect();
        int flags = CountPayloads() == before + 1 ? 1 : 0;
        if (retained.FullName == IdentityText) flags |= 2;
        return flags;
    }

    public static int Lifetime(int x)
    {
        Collect();
        int before = CountPayloads();
        int flags = RetainAssembly(before);
        Collect();
        if (CountPayloads() == before) flags |= 4;
        return x ^ flags;
    }

    private static void Write(string name, Func<int, int> method)
    {
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("StreamCases\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CASES*/
    }

    public static int NullSymbols(int x)
    {
        var owner = new AssemblyLoadContext("symbols", true);
        var input = new MemoryStream(Left());
        var assembly = owner.LoadFromStream(input, null);
        int flags = 0;
        if (AssemblyLoadContext.GetLoadContext(assembly) == owner) flags |= 1;
        if (input.Position == input.Length && input.CanRead) flags |= 2;
        if (owner.LoadFromStream(new MemoryStream(Left())) == assembly) flags |= 4;
        owner.Unload();
        return x ^ flags;
    }

    public static int NullArguments(int x)
    {
        var owner = new AssemblyLoadContext("null", true);
        int flags = 0;
        try { owner.LoadFromStream(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assembly") flags |= 1; }
        try { owner.LoadFromStream(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assembly") flags |= 2; }
        if (owner.Assemblies.ToArray().Length == 0) flags |= 4;
        owner.Unload();
        return x ^ flags;
    }

    private static byte[] BadImage()
    {
        var bytes = new byte[4];
        bytes[0] = 1;
        bytes[1] = 2;
        bytes[2] = 3;
        bytes[3] = 4;
        return bytes;
    }

    public static int InvalidImage(int x)
    {
        var owner = new AssemblyLoadContext("invalid", true);
        var input = new MemoryStream(BadImage());
        int flags = 0;
        try { owner.LoadFromStream(input); }
        catch (BadImageFormatException) { flags |= 1; }
        if (input.Position == 4 && owner.Assemblies.ToArray().Length == 0) flags |= 2;
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        try { owner.LoadFromStream(new MemoryStream(BadImage())); }
        catch (BadImageFormatException) { flags |= 4; }
        if (owner.Assemblies.Contains(assembly) && owner.Assemblies.ToArray().Length == 1) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int EmptyInput(int x)
    {
        var owner = new AssemblyLoadContext("empty", true);
        var empty = new MemoryStream(new byte[0]);
        var finished = new MemoryStream(Left());
        finished.Position = finished.Length;
        var past = new MemoryStream(BadImage());
        past.Position = 5;
        int flags = 0;
        try { owner.LoadFromStream(empty); }
        catch (BadImageFormatException) { if (empty.Position == 0) flags |= 1; }
        try { owner.LoadFromStream(finished); }
        catch (BadImageFormatException) { if (finished.Position == finished.Length) flags |= 2; }
        try { owner.LoadFromStream(past); }
        catch (BadImageFormatException) { if (past.Position == 5) flags |= 4; }
        if (owner.Assemblies.ToArray().Length == 0) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int ClosedInput(int x)
    {
        var owner = new AssemblyLoadContext("closed", true);
        var closed = new MemoryStream(Left());
        closed.Close();
        int flags = 0;
        try { owner.LoadFromStream(closed); }
        catch (ObjectDisposedException) { flags |= 1; }
        if (owner.Assemblies.ToArray().Length == 0) flags |= 2;
        owner.Unload();
        try { owner.LoadFromStream(closed); }
        catch (ObjectDisposedException) { flags |= 4; }
        return x ^ flags;
    }

    public static int AfterUnload(int x)
    {
        var owner = new AssemblyLoadContext("retired", true);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        owner.Unload();
        var valid = new MemoryStream(Left());
        var invalid = new MemoryStream(BadImage());
        int flags = 0;
        try { owner.LoadFromStream(valid); }
        catch (InvalidOperationException) { if (valid.Position == valid.Length) flags |= 1; }
        try { owner.LoadFromStream(invalid); }
        catch (InvalidOperationException) { if (invalid.Position == 4) flags |= 2; }
        try { owner.LoadFromStream(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assembly") flags |= 4; }
        if (owner.Assemblies.Contains(assembly) && owner.Assemblies.ToArray().Length == 1) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly[] SaveSnapshot()
    {
        var owner = new AssemblyLoadContext("snapshot", true);
        owner.LoadFromStream(new MemoryStream(Left()));
        var saved = AppDomain.CurrentDomain.GetAssemblies();
        owner.Unload();
        return saved;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int SnapshotCount(Assembly[] saved)
    {
        int count = 0;
        for (int i = 0; i < saved.Length; ++i)
            if (saved[i].FullName == IdentityText) ++count;
        return count;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int RetainSnapshot(int before)
    {
        var saved = SaveSnapshot();
        Collect();
        int flags = CountPayloads() == before + 1 ? 1 : 0;
        if (SnapshotCount(saved) == before + 1) flags |= 2;
        return flags;
    }

    public static int Snapshot(int x)
    {
        Collect();
        var original = AppDomain.CurrentDomain.GetAssemblies();
        int before = SnapshotCount(original);
        int flags = RetainSnapshot(before);
        Collect();
        if (SnapshotCount(original) == before) flags |= 4;
        if (CountPayloads() == before) flags |= 8;
        return x ^ flags;
    }

    // Unlike Snapshot, the array never crosses a method boundary here.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int HoldLocalSnapshot(int before)
    {
        var owner = new AssemblyLoadContext("local-snapshot", true);
        owner.LoadFromStream(new MemoryStream(Left()));
        var saved = AppDomain.CurrentDomain.GetAssemblies();
        owner.Unload();
        Collect();
        int flags = CountPayloads() == before + 1 ? 1 : 0;
        int count = 0;
        for (int i = 0; i < saved.Length; ++i)
            if (saved[i].FullName == IdentityText) ++count;
        if (count == before + 1) flags |= 2;
        return flags;
    }

    public static int LocalSnapshot(int x)
    {
        Collect();
        int before = CountPayloads();
        int flags = HoldLocalSnapshot(before);
        Collect();
        if (CountPayloads() == before) flags |= 4;
        return x ^ flags;
    }

    // Exercise each direction of the Assembly[] call boundary without loading a payload.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CountCaller(Assembly[] snapshot)
    {
        var host = Assembly.GetExecutingAssembly();
        int count = 0;
        for (int i = 0; i < snapshot.Length; ++i)
            if (snapshot[i] == host) ++count;
        return count;
    }

    public static int ArrayArgument(int x)
    {
        return x ^ CountCaller(AppDomain.CurrentDomain.GetAssemblies());
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly[] ReadSnapshot() => AppDomain.CurrentDomain.GetAssemblies();

    public static int ArrayReturn(int x)
    {
        var snapshot = ReadSnapshot();
        var host = Assembly.GetExecutingAssembly();
        int count = 0;
        for (int i = 0; i < snapshot.Length; ++i)
            if (snapshot[i] == host) ++count;
        return x ^ count;
    }

    public static int OpenAcrossUnload(int x)
    {
        var owner = new AssemblyLoadContext("resource-reader", true);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        var data = assembly.GetManifestResourceStream("Neutral.bin");
        int flags = data.ReadByte() == 0x23 ? 1 : 0;
        owner.Unload();
        if (data.ReadByte() == 0x98) flags |= 2;
        Collect();
        if (data.ReadByte() == 0xe4 && data.ReadByte() == -1) flags |= 4;
        if (assembly.GetManifestResourceStream("Neutral.bin").ReadByte() == 0x23) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream AcquireResource()
    {
        var owner = new AssemblyLoadContext("resource-only", true);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        var data = assembly.GetManifestResourceStream("Neutral.bin");
        owner.Unload();
        return data;
    }

    // No direct reference to the defining Assembly survives AcquireResource.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int HoldResource(int before)
    {
        var data = AcquireResource();
        Collect();
        int count = CountPayloads();
        int flags = 0;
        if (count == before + 1) flags |= 1;
        if (count == before) flags |= 2;
        if (data.ReadByte() == 0x23 && data.ReadByte() == 0x98 &&
            data.ReadByte() == 0xe4 && data.ReadByte() == -1) flags |= 4;
        return flags;
    }

    public static int StreamOnly(int x)
    {
        Collect();
        int before = CountPayloads();
        int flags = HoldResource(before);
        Collect();
        if (CountPayloads() == before) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int HoldDisposed(int before)
    {
        var data = AcquireResource();
        data.Dispose();
        Collect();
        int count = CountPayloads();
        int flags = 0;
        if (count == before + 1) flags |= 1;
        if (count == before) flags |= 2;
        if (!data.CanRead) flags |= 4;
        try { data.ReadByte(); }
        catch (ObjectDisposedException) { flags |= 8; }
        return flags;
    }

    public static int Disposed(int x)
    {
        Collect();
        int before = CountPayloads();
        int flags = HoldDisposed(before);
        Collect();
        if (CountPayloads() == before) flags |= 16;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int LoadOnce(byte[] buffer)
    {
        var owner = new AssemblyLoadContext("cycle", true);
        var assembly = owner.LoadFromStream(new MemoryStream(buffer));
        int valid = 0;
        if (AssemblyLoadContext.GetLoadContext(assembly) == owner && assembly.FullName == IdentityText)
            valid = 1;
        owner.Unload();
        return valid;
    }

    public static int Churn(int x)
    {
        Collect();
        int before = CountPayloads();
        var buffer = Left();
        int cycles = x == 0 ? 288 : 1;
        int loaded = 0;
        int flags = 1;
        for (int i = 0; i < cycles; ++i)
        {
            loaded += LoadOnce(buffer);
            if ((i & 31) == 31)
            {
                Collect();
                if (CountPayloads() != before) flags = 0;
            }
        }
        if (loaded == cycles) flags |= 2;
        Collect();
        if (CountPayloads() == before) flags |= 4;
        if (LoadOnce(buffer) == 1) flags |= 8;
        Collect();
        if (CountPayloads() == before) flags |= 16;
        return x ^ flags;
    }
}
