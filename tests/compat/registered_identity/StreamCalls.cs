using System.Reflection;
using System.Runtime.Loader;

namespace Registered;

public static class Entry
{
    private const string Simple = "RegisteredPayload";
    private const string Full = Simple + ", Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";

    private static byte[] Left()
    {
        /*LEFT*/
    }

    private static byte[] Right()
    {
        /*RIGHT*/
    }

    public static int ByString(int x) =>
        x ^ Assembly.Load(Simple).GetManifestResourceStream("Neutral.bin")!.ReadByte();

    public static int ByName(int x) =>
        x ^ Assembly.Load(new AssemblyName(Full)).GetManifestResourceStream("Neutral.bin")!.ReadByte();

    public static int ByContext(int x) =>
        x ^ AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(Simple))
            .GetManifestResourceStream("Neutral.bin")!.ReadByte();

    // Keep the stream operation at the entry point, including when it fails
    // before any name lookup. Compare managed object identity in the same call.
    public static int StreamLeft(int x)
    {
        var a = AssemblyLoadContext.Default.LoadFromStream(new MemoryStream(Left()));
        int bits = a.GetManifestResourceStream("Neutral.bin")!.ReadByte();
        if (a == Assembly.Load(Simple)) bits |= 256;
        if (a == Assembly.Load(new AssemblyName(Full))) bits |= 512;
        if (a == AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(Full))) bits |= 1024;
        return x ^ bits;
    }

    public static int StreamRight(int x)
    {
        var a = AssemblyLoadContext.Default.LoadFromStream(new MemoryStream(Right()));
        int bits = a.GetManifestResourceStream("Neutral.bin")!.ReadByte();
        if (a == Assembly.Load(Simple)) bits |= 256;
        if (a == Assembly.Load(new AssemblyName(Full))) bits |= 512;
        if (a == AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(Full))) bits |= 1024;
        return x ^ bits;
    }

    private static int Recover(int x, bool left)
    {
        var owner = AssemblyLoadContext.Default;
        var first = Assembly.Load(Simple);
        int bits = 0;
        if (first == Assembly.Load(new AssemblyName(Full))) bits |= 1;
        if (first.FullName == Full && AssemblyLoadContext.GetLoadContext(first) == owner) bits |= 2;
        int marker = left ? 0x23 : 0x6a;
        if (first.GetManifestResourceStream("Neutral.bin")!.ReadByte() == marker) bits |= 4;
        var same = new MemoryStream(left ? Left() : Right());
        if (first == owner.LoadFromStream(same, null)) bits |= 8;
        if (same.Position == same.Length) bits |= 16;
        var other = new MemoryStream(left ? Right() : Left());
        try { owner.LoadFromStream(other); }
        catch (FileLoadException) { bits |= 32; }
        if (other.Position == other.Length) bits |= 64;
        if (first == Assembly.Load(Simple)) bits |= 128;
        if (first == Assembly.Load(new AssemblyName(Full))) bits |= 256;
        if (first == owner.LoadFromAssemblyName(new AssemblyName(Full))) bits |= 512;
        var again = owner.LoadFromStream(new MemoryStream(left ? Left() : Right()));
        if (first == again) bits |= 1024;
        if (again.GetManifestResourceStream("Neutral.bin")!.ReadByte() == marker) bits |= 2048;
        return x ^ bits;
    }

    public static int RecoverLeft(int x) => Recover(x, true);
    public static int RecoverRight(int x) => Recover(x, false);

    private static int Scopes(int x, bool registered)
    {
        var original = registered ? Assembly.Load(Simple) : Assembly.GetExecutingAssembly();
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        var a = left.LoadFromStream(new MemoryStream(Left()));
        var b = right.LoadFromStream(new MemoryStream(Right()));
        int bits = 0;
        if (a != b && a != original && b != original) bits |= 1;
        if (AssemblyLoadContext.GetLoadContext(a) == left) bits |= 2;
        if (AssemblyLoadContext.GetLoadContext(b) == right) bits |= 4;
        if (left.LoadFromAssemblyName(new AssemblyName(Full)) == a) bits |= 8;
        if (right.LoadFromAssemblyName(new AssemblyName(Simple)) == b) bits |= 16;
        if (a.GetManifestResourceStream("Neutral.bin")!.ReadByte() == 0x23) bits |= 32;
        if (b.GetManifestResourceStream("Neutral.bin")!.ReadByte() == 0x6a) bits |= 64;
        left.Unload();
        if (right.LoadFromStream(new MemoryStream(Right())) == b) bits |= 128;
        if (right.LoadFromAssemblyName(new AssemblyName(Full)) == b) bits |= 256;
        right.Unload();
        if (!registered || Assembly.Load(Simple) == original) bits |= 512;
        if (!registered || Assembly.Load(new AssemblyName(Full)) == original) bits |= 1024;
        return x ^ bits;
    }

    public static int CustomOnly(int x) => Scopes(x, false);
    public static int WithDefault(int x) => Scopes(x, true);
    public static int Control(int x) => x ^ 81;
}
