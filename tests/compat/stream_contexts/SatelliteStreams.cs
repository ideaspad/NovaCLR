using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class SatelliteStreams
{
    private const string Payload = "Probe.resources";
    private const string French = Payload + ", Version=2.1.0.0, Culture=fr, PublicKeyToken=null";
    private const string German = Payload + ", Version=2.1.0.0, Culture=de, PublicKeyToken=null";
    private const string Canadian = Payload + ", Version=2.1.0.0, Culture=fr-CA, PublicKeyToken=null";

    private static Assembly Load(AssemblyLoadContext owner, string name)
    {
        using Stream file = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        return owner.LoadFromStream(file);
    }

    private static int Read(Assembly source)
    {
        using Stream data = source.GetManifestResourceStream("Neutral.bin");
        return data.ReadByte();
    }

    private static int Pair(bool reversed)
    {
        var owner = new AssemblyLoadContext("pair", true);
        try
        {
            Assembly first = Load(owner, reversed ? "De.dll" : "Fr.dll");
            Assembly second = Load(owner, reversed ? "Fr.dll" : "De.dll");
            Assembly fr = reversed ? second : first;
            Assembly de = reversed ? first : second;
            int flags = fr != de && owner.Assemblies.Count() == 2 ? 1 : 0;
            if (fr.FullName == French && de.FullName == German) flags |= 2;
            if (fr.GetName().CultureName == "fr" && de.GetName().CultureName == "de") flags |= 4;
            if (Read(fr) == 42 && Read(de) == 27) flags |= 8;
            if (owner.LoadFromAssemblyName(new AssemblyName(French)) == fr &&
                owner.LoadFromAssemblyName(new AssemblyName(German)) == de) flags |= 16;
            if (Load(owner, "Fr.dll") == fr && Load(owner, "De.dll") == de) flags |= 32;
            try { Load(owner, "FrOther.dll"); }
            catch (FileLoadException) { flags |= 64; }
            if (Read(fr) == 42 && Read(de) == 27 && owner.Assemblies.Count() == 2) flags |= 128;
            return flags;
        }
        finally { owner.Unload(); }
    }

    public static int FrenchFirst(int x) => x ^ Pair(false);
    public static int GermanFirst(int x) => x ^ Pair(true);

    public static int Specific(int x)
    {
        var owner = new AssemblyLoadContext("specific", true);
        try
        {
            var fr = Load(owner, "Fr.dll");
            var ca = Load(owner, "FrCa.dll");
            int flags = fr != ca && Read(fr) == 42 && Read(ca) == 75 ? 1 : 0;
            if (ca.FullName == Canadian && ca.GetName().CultureName == "fr-CA") flags |= 2;
            if (owner.LoadFromAssemblyName(new AssemblyName(Payload + ", Culture=FR-ca")) == ca) flags |= 4;
            if (owner.LoadFromAssemblyName(new AssemblyName(Payload + ", Culture=fr")) == fr) flags |= 8;
            var scope = owner.EnterContextualReflection();
            try
            {
                if (Assembly.Load(Canadian) == ca && Assembly.Load(new AssemblyName(French)) == fr)
                    flags |= 16;
            }
            finally { scope.Dispose(); }
            if (AssemblyLoadContext.GetLoadContext(ca) == owner && owner.Assemblies.Count() == 2) flags |= 32;
            return flags ^ x;
        }
        finally { owner.Unload(); }
    }

    public static int NeutralMiss(int x)
    {
        var owner = new AssemblyLoadContext("miss", true);
        try
        {
            var fr = Load(owner, "Fr.dll");
            int flags = 0;
            try { owner.LoadFromAssemblyName(new AssemblyName(Payload)); }
            catch (FileNotFoundException) { flags |= 1; }
            try { owner.LoadFromAssemblyName(new AssemblyName(Payload + ", Culture=neutral")); }
            catch (FileNotFoundException) { flags |= 2; }
            try { owner.LoadFromAssemblyName(new AssemblyName(German)); }
            catch (FileNotFoundException) { flags |= 4; }
            if (owner.LoadFromAssemblyName(new AssemblyName(French)) == fr && Read(fr) == 42) flags |= 8;
            return flags ^ x;
        }
        finally { owner.Unload(); }
    }

    private static int Mixed(bool reversed)
    {
        var owner = new AssemblyLoadContext("mixed", true);
        try
        {
            var first = Load(owner, reversed ? "Neutral.dll" : "Fr.dll");
            var second = Load(owner, reversed ? "Fr.dll" : "Neutral.dll");
            var fr = reversed ? second : first;
            var neutral = reversed ? first : second;
            int flags = Read(fr) == 42 && Read(neutral) == 8 ? 1 : 0;
            if (owner.LoadFromAssemblyName(new AssemblyName(Payload)) == neutral) flags |= 2;
            if (owner.LoadFromAssemblyName(new AssemblyName(Payload + ", Culture=neutral")) == neutral) flags |= 4;
            if (owner.LoadFromAssemblyName(new AssemblyName(French)) == fr) flags |= 8;
            return flags;
        }
        finally { owner.Unload(); }
    }

    public static int SatelliteFirst(int x) => x ^ Mixed(false);
    public static int NeutralFirst(int x) => x ^ Mixed(true);

    public static int DifferentOwners(int x)
    {
        var left = new AssemblyLoadContext("a", true);
        var right = new AssemblyLoadContext("b", true);
        try
        {
            var fr = Load(left, "Fr.dll");
            var other = Load(right, "FrOther.dll");
            var de = Load(left, "De.dll");
            int flags = fr != other && fr.FullName == other.FullName ? 1 : 0;
            if (Read(fr) == 42 && Read(other) == 31 && Read(de) == 27) flags |= 2;
            var request = new AssemblyName(French);
            if (left.LoadFromAssemblyName(request) == fr && right.LoadFromAssemblyName(request) == other) flags |= 4;
            try { right.LoadFromAssemblyName(new AssemblyName(German)); }
            catch (FileNotFoundException) { flags |= 8; }
            if (left.Assemblies.Count() == 2 && right.Assemblies.Count() == 1) flags |= 16;
            return x ^ flags;
        }
        finally
        {
            right.Unload();
            left.Unload();
        }
    }

    public static int Recover(int x)
    {
        var owner = new AssemblyLoadContext("recover", true);
        try
        {
            var fr = Load(owner, "Fr.dll");
            var request = new AssemblyName(German);
            int flags = 0;
            try { owner.LoadFromAssemblyName(request); }
            catch (FileNotFoundException) { flags |= 1; }
            var de = Load(owner, "De.dll");
            if (owner.LoadFromAssemblyName(request) == de) flags |= 2;
            var low = new AssemblyName(Payload + ", Version=2.0.0.0, Culture=fr, PublicKeyToken=null");
            if (owner.LoadFromAssemblyName(low) == fr) flags |= 4;
            try { owner.LoadFromAssemblyName(new AssemblyName(Payload + ", Version=3.0.0.0, Culture=fr")); }
            catch (FileNotFoundException) { flags |= 8; }
            if (Read(fr) == 42 && Read(de) == 27 && owner.Assemblies.Count() == 2) flags |= 16;
            return x ^ flags;
        }
        finally { owner.Unload(); }
    }

    private static Stream OpenAfterUnload(bool french)
    {
        var owner = new AssemblyLoadContext("route", true);
        var fr = Load(owner, "Fr.dll");
        var de = Load(owner, "De.dll");
        var result = (french ? fr : de).GetManifestResourceStream("Neutral.bin");
        owner.Unload();
        return result;
    }

    public static int KeepStreams(int x)
    {
        using Stream de = OpenAfterUnload(false);
        using Stream fr = OpenAfterUnload(true);
        GC.Collect();
        int flags = de.ReadByte() == 27 && fr.ReadByte() == 42 ? 1 : 0;
        if (de.ReadByte() == 0 && de.ReadByte() == 255 && de.ReadByte() == -1) flags |= 2;
        if (fr.ReadByte() == 0 && fr.ReadByte() == 255 && fr.ReadByte() == -1) flags |= 4;
        return x ^ flags;
    }

    public static int Registered(int x)
    {
        var owner = AssemblyLoadContext.Default;
        var fr = Assembly.Load(French);
        var de = owner.LoadFromAssemblyName(new AssemblyName(German));
        int flags = fr != de && Read(fr) == 42 && Read(de) == 27 ? 1 : 0;
        if (Assembly.Load(Payload + ", Culture=fr") == fr &&
            Assembly.Load(new AssemblyName(Payload + ", Culture=DE")) == de) flags |= 2;
        if (Load(owner, "Fr.dll") == fr && Load(owner, "De.dll") == de) flags |= 4;
        try { Load(owner, "FrOther.dll"); }
        catch (FileLoadException) { flags |= 8; }
        if (Read(fr) == 42 && Read(de) == 27) flags |= 16;
        return x ^ flags;
    }

    public static int MissingDefault(int x)
    {
        int flags = 0;
        try { Assembly.Load(Payload); }
        catch (FileNotFoundException) { flags |= 1; }
        try { Assembly.Load(Payload + ", Culture=neutral"); }
        catch (FileNotFoundException) { flags |= 2; }
        if (Read(Assembly.Load(French)) == 42) flags |= 4;
        return x ^ flags;
    }

    public static int NeutralDefault(int x)
    {
        var owner = AssemblyLoadContext.Default;
        var neutral = Assembly.Load(Payload);
        int flags = Read(neutral) == 8 && neutral.GetName().CultureName == "" ? 1 : 0;
        if (Assembly.Load(Payload + ", Culture=neutral") == neutral) flags |= 2;
        if (Load(owner, "Neutral.dll") == neutral) flags |= 4;
        if (Read(Assembly.Load(German)) == 27 && Read(Assembly.Load(French)) == 42) flags |= 8;
        return x ^ flags;
    }

    public static int Supplement(int x)
    {
        var owner = AssemblyLoadContext.Default;
        var fr = Assembly.Load(French);
        var de = Load(owner, "De.dll");
        int flags = Read(fr) == 42 && Read(de) == 27 ? 1 : 0;
        if (owner.LoadFromAssemblyName(new AssemblyName(German)) == de) flags |= 2;
        if (Load(owner, "Fr.dll") == fr && Load(owner, "De.dll") == de) flags |= 4;
        return x ^ flags;
    }

    public static int ExactVersion(int x)
    {
        var fr = Assembly.Load(French);
        int flags = 0;
        if (Assembly.Load(Payload + ", Version=2.1.0.0, Culture=fr") == fr) flags |= 1;
        var name = new AssemblyName(Payload + ", Culture=FR, Version=2.1.0.0");
        if (AssemblyLoadContext.Default.LoadFromAssemblyName(name) == fr) flags |= 2;
        try { Assembly.Load(Payload + ", Version=3.0.0.0, Culture=fr"); }
        catch (FileNotFoundException) { flags |= 4; }
        if (Read(fr) == 42) flags |= 8;
        return x ^ flags;
    }

    // The C host can admit two different images with exactly the same
    // identity. The default .NET context does not allow this setup.
    public static int Ambiguous(int x)
    {
        int flags = 0;
        try { Assembly.Load(French); }
        catch (FileLoadException) { flags |= 1; }
        try { Assembly.Load(Payload + ", Culture=fr"); }
        catch (FileLoadException) { flags |= 2; }
        try { Load(AssemblyLoadContext.Default, "Fr.dll"); }
        catch (FileLoadException) { flags |= 4; }
        if (Read(Assembly.Load(German)) == 27) flags |= 8;
        if (Read(Assembly.Load(Payload)) == 8) flags |= 16;
        return x ^ flags;
    }

    // An admitted image is selected by the host registry's exact version
    // and token rules, independent of stream policy in a private context.
    public static int StrictRegistration(int x)
    {
        int flags = 0;
        try { Assembly.Load(Payload + ", Version=2.0.0.0, Culture=fr, PublicKeyToken=null"); }
        catch (FileNotFoundException) { flags |= 1; }
        try { Assembly.Load(Payload + ", Version=2.1.0.0, Culture=fr, PublicKeyToken=0011223344556677"); }
        catch (FileNotFoundException) { flags |= 2; }
        try { Assembly.Load(Payload + ", Version=2.1.0.0, Culture=fr-CA, PublicKeyToken=null"); }
        catch (FileNotFoundException) { flags |= 4; }
        if (Read(Assembly.Load(French)) == 42 && Read(Assembly.Load(German)) == 27) flags |= 8;
        return x ^ flags;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("SatelliteStreams\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        if (args.Length == 0)
        {
            Write(nameof(FrenchFirst), FrenchFirst);
            Write(nameof(GermanFirst), GermanFirst);
            Write(nameof(Specific), Specific);
            Write(nameof(NeutralMiss), NeutralMiss);
            Write(nameof(SatelliteFirst), SatelliteFirst);
            Write(nameof(NeutralFirst), NeutralFirst);
            Write(nameof(DifferentOwners), DifferentOwners);
            Write(nameof(Recover), Recover);
            Write(nameof(KeepStreams), KeepStreams);
            return;
        }
        // Only the independent reference executes Main. NovaCLR's host
        // admits the corresponding images separately through the C ABI.
        foreach (string file in args)
            Load(AssemblyLoadContext.Default, file);
        Write(nameof(ExactVersion), ExactVersion);
        if (args.Length == 1)
        {
            Write(nameof(MissingDefault), MissingDefault);
            Write(nameof(Supplement), Supplement);
            return;
        }
        Write(nameof(Registered), Registered);
        if (args.Length == 2) Write(nameof(MissingDefault), MissingDefault);
        else Write(nameof(NeutralDefault), NeutralDefault);
    }
}
