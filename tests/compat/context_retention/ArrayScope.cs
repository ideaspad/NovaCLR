using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public sealed class Marker : IMarker { }
public sealed class Other { }
public sealed class Box<T> { }
public interface IMarker { }

public static class ArrayScope
{
    public static int Bytes(int x) => Array.Empty<byte>().Length ^ x;
    public static int MarkerLength(int x) => Array.Empty<Marker>().Length ^ x;
    public static int BoxLength(int x) => Array.Empty<Box<string>>().Length ^ x;
    public static int Longs(int x) => Array.Empty<long>().Length ^ x;

    private static T[] Source<T>() => Array.Empty<T>();
    private static U[] Forward<T, U>() => Source<U>();
    private static T[] From<T>(T value) => Array.Empty<T>();
    private static T[] Pass<T>(T[] items) => ReferenceEquals(items, Source<T>()) ? items : Array.Empty<T>();
    private static class Holder<T>
    {
        public static T[] First<U>() => Array.Empty<T>();
        public static U[] Second<U>() => Array.Empty<U>();
        public static T[] Via<U>() => Forward<U, T>();
    }

    public static int Named(int x)
    {
        var a = Array.Empty<Marker>();
        var b = Source<Marker>();
        var other = Source<Other>();
        int flags = a.Length == 0 && ReferenceEquals(a, b) ? 1 : 0;
        if (!ReferenceEquals(a, other) && !ReferenceEquals(a, Array.Empty<object>())) flags |= 2;
        if (a.GetType() == typeof(Marker[]) && other.GetType() == typeof(Other[])) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(a, Holder<Marker>.First<Other>()) &&
            ReferenceEquals(other, Holder<Marker>.Second<Other>())) flags |= 8;
        return x ^ flags;
    }

    public static int Closed(int x)
    {
        var a = Array.Empty<Box<string>>();
        var b = Source<Box<object>>();
        var c = Forward<Marker, Box<Marker>>();
        int flags = a.Length + b.Length + c.Length == 0 ? 1 : 0;
        if (ReferenceEquals(a, Source<Box<string>>()) && !ReferenceEquals(a, b)) flags |= 2;
        if (ReferenceEquals(c, Array.Empty<Box<Marker>>()) &&
            !ReferenceEquals(c, Source<Box<Other>>())) flags |= 4;
        if (a.GetType() == typeof(Box<string>[]) && c.GetType() == typeof(Box<Marker>[])) flags |= 8;
        return x ^ flags;
    }

    private static Box<T>[] Boxed<T>() where T : class => Array.Empty<Box<T>>();
    private static T[] Constrained<T>() where T : class => Array.Empty<T>();

    public static int Nested(int x)
    {
        var strings = Source<Box<string[]>>();
        var objects = Source<Box<object[]>>();
        var named = Source<Box<Box<Marker>>>();
        int flags = ReferenceEquals(strings, Array.Empty<Box<string[]>>()) ? 1 : 0;
        if (ReferenceEquals(objects, Array.Empty<Box<object[]>>()) && !ReferenceEquals(strings, objects)) flags |= 2;
        if (ReferenceEquals(named, Boxed<Box<Marker>>()) &&
            !ReferenceEquals(named, Source<Box<Box<Other>>>())) flags |= 4;
        if (ReferenceEquals(Boxed<string>(), Source<Box<string>>()) &&
            ReferenceEquals(Boxed<object>(), Source<Box<object>>())) flags |= 8;
        return x ^ flags;
    }

    public static int Interface(int x)
    {
        IMarker[] derived = Constrained<Marker>();
        var declared = Array.Empty<IMarker>();
        int flags = ReferenceEquals(derived, Array.Empty<Marker>()) ? 1 : 0;
        if (ReferenceEquals(declared, Source<IMarker>()) && !ReferenceEquals(declared, derived)) flags |= 2;
        if (derived.GetType() == typeof(Marker[]) && declared.GetType() == typeof(IMarker[])) flags |= 4;
        if (ReferenceEquals(Constrained<string>(), Array.Empty<string>()) &&
            ReferenceEquals(Constrained<object>(), Array.Empty<object>())) flags |= 8;
        return x ^ flags;
    }

    public static int NamedFault(int x)
    {
        object[] items = Array.Empty<Marker>();
        int flags = items is Marker[] && items is not Other[] ? 1 : 0;
        try { items[0] = new object(); }
        catch (IndexOutOfRangeException) { flags |= 2; }
        GC.Collect();
        if (ReferenceEquals(items, Array.Empty<Marker>())) flags |= 4;
        if (!ReferenceEquals(items, new Marker[0]) && items.GetType() == typeof(Marker[])) flags |= 8;
        return x ^ flags;
    }

    public static int ReferenceArgs(int x)
    {
        var text = From("text");
        var objects = From(new object());
        int flags = ReferenceEquals(text, Holder<string>.First<object>()) ? 1 : 0;
        if (ReferenceEquals(objects, Holder<string>.Second<object>())) flags |= 2;
        if (ReferenceEquals(text, Array.Empty<string>()) && !ReferenceEquals(text, objects)) flags |= 4;
        if (ReferenceEquals(objects, Array.Empty<object>()) && ReferenceEquals(Pass(new Marker[1]), Source<Marker>()))
            flags |= 8;
        return x ^ flags;
    }

    public static int Wides(int x)
    {
        var signed = Array.Empty<long>();
        var unsigned = Array.Empty<ulong>();
        var floating = Array.Empty<double>();
        int flags = signed.Length + unsigned.Length + floating.Length == 0 ? 1 : 0;
        if (!ReferenceEquals(signed, unsigned) && !ReferenceEquals(unsigned, floating)) flags |= 2;
        try { signed[0] = 8L; }
        catch (IndexOutOfRangeException) { flags |= 4; }
        GC.Collect();
        if (ReferenceEquals(signed, Array.Empty<long>()) &&
            !ReferenceEquals(floating, new double[0])) flags |= 8;
        return x ^ flags;
    }

    public static int Narrows(int x)
    {
        var signed = Array.Empty<sbyte>();
        var first = Array.Empty<short>();
        var second = Array.Empty<ushort>();
        var characters = Array.Empty<char>();
        int flags = signed.Length + first.Length + second.Length + characters.Length == 0 ? 1 : 0;
        if (!ReferenceEquals(signed, Array.Empty<byte>()) && !ReferenceEquals(first, second)) flags |= 2;
        try { first[0] = 5; }
        catch (IndexOutOfRangeException) { flags |= 4; }
        if (!ReferenceEquals(second, characters) && !ReferenceEquals(characters, new char[0]) &&
            characters.AsSpan().Length == 0) flags |= 8;
        return x ^ flags;
    }

    public static int Medium(int x)
    {
        var a = Array.Empty<uint>();
        var b = Array.Empty<float>();
        int flags = a.Length + b.Length == 0 ? 1 : 0;
        if (!ReferenceEquals(a, Array.Empty<int>()) && !ReferenceEquals(a, b)) flags |= 2;
        GC.Collect();
        if (ReferenceEquals(a, Array.Empty<uint>())) flags |= 4;
        if (ReferenceEquals(b, Array.Empty<float>()) && !ReferenceEquals(a, new uint[0])) flags |= 8;
        return x ^ flags;
    }

    public static int Repeat(int x)
    {
        var a = Source<long>();
        var b = Source<ulong>();
        int flags = ReferenceEquals(a, Array.Empty<long>()) ? 1 : 0;
        if (ReferenceEquals(b, Array.Empty<ulong>()) && !ReferenceEquals(a, b)) flags |= 2;
        if (ReferenceEquals(Forward<uint, byte>(), Array.Empty<byte>()) &&
            ReferenceEquals(Forward<int, short>(), Array.Empty<short>())) flags |= 4;
        if (ReferenceEquals(Forward<ulong, long>(), a) &&
            ReferenceEquals(Forward<byte, double>(), Array.Empty<double>())) flags |= 8;
        return x ^ flags;
    }

    public static int Owners(int x)
    {
        var first = Holder<long>.First<ulong>();
        var second = Holder<long>.Second<ulong>();
        int flags = ReferenceEquals(first, Source<long>()) ? 1 : 0;
        if (ReferenceEquals(second, Source<ulong>()) && !ReferenceEquals(first, second)) flags |= 2;
        if (ReferenceEquals(Holder<uint>.Via<byte>(), Array.Empty<uint>()) &&
            ReferenceEquals(Holder<byte>.Via<uint>(), Array.Empty<byte>())) flags |= 4;
        if (ReferenceEquals(Holder<ulong>.Second<long>(), first)) flags |= 8;
        return x ^ flags;
    }

    public static int Vectors(int x)
    {
        int flags = ReferenceEquals(Source<sbyte>(), Array.Empty<sbyte>()) ? 1 : 0;
        if (ReferenceEquals(Source<ushort>(), Array.Empty<ushort>()) &&
            ReferenceEquals(Source<char>(), Array.Empty<char>())) flags |= 2;
        if (ReferenceEquals(Source<float>(), Array.Empty<float>()) &&
            ReferenceEquals(Source<int>(), Array.Empty<int>())) flags |= 4;
        if (ReferenceEquals(Source<object>(), Array.Empty<object>()) &&
            ReferenceEquals(Source<string>(), Array.Empty<string>())) flags |= 8;
        return x ^ flags;
    }

    public static int Forwarded(int x)
    {
        var first = From((long)x);
        var second = From((ulong)x);
        int flags = ReferenceEquals(Pass(first), Array.Empty<long>()) ? 1 : 0;
        if (ReferenceEquals(Pass(second), Array.Empty<ulong>()) &&
            !ReferenceEquals(first, second)) flags |= 2;
        if (ReferenceEquals(Pass(new short[1]), From((short)x)) &&
            ReferenceEquals(From((ushort)x), Array.Empty<ushort>())) flags |= 4;
        if (ReferenceEquals(Pass(From((float)x)), Array.Empty<float>()) &&
            ReferenceEquals(Pass(From((double)x)), Array.Empty<double>())) flags |= 8;
        return x ^ flags;
    }

    public static int WidePeer(int x)
    {
        var owner = new AssemblyLoadContext("wide", true);
        var type = Open(owner);
        var a = type.GetMethod("LongValues")!.Invoke(null, null);
        var b = type.GetMethod("UnsignedValues")!.Invoke(null, null);
        var c = type.GetMethod("FloatValues")!.Invoke(null, null);
        int flags = ReferenceEquals(a, Source<long>()) ? 1 : 0;
        if (ReferenceEquals(b, Source<ulong>())) flags |= 2;
        if (ReferenceEquals(c, Source<double>())) flags |= 4;
        owner.Unload();
        GC.Collect();
        if (ReferenceEquals(a, type.GetMethod("LongValues")!.Invoke(null, null))) flags |= 8;
        return x ^ flags;
    }

    public static int RejectLongs(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var item = Open(owner).GetMethod("LocalLongValues")!.Invoke(null, null);
        owner.Unload();
        return ReferenceEquals(item, Array.Empty<long>()) ? x : x ^ 15;
    }

    public static int Numbers(int x) => Array.Empty<int>().Length ^ x;
    public static int Objects(int x) => Array.Empty<object>().Length ^ x;
    public static int Texts(int x) => Array.Empty<string>().Length ^ x;

    private static Type Open(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Peer.dll")!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image.GetType("ArrayPeer", true)!;
    }

    public static int Numeric(int x)
    {
        var owner = new AssemblyLoadContext("numbers", true);
        var type = Open(owner);
        var other = type.GetMethod("Octets")!.Invoke(null, null);
        var values = type.GetMethod("Values")!.Invoke(null, null);
        int flags = ReferenceEquals(other, Array.Empty<byte>()) ? 1 : 0;
        if (ReferenceEquals(values, Array.Empty<int>())) flags |= 2;
        owner.Unload();
        GC.Collect();
        if (!ReferenceEquals(other, values) && !ReferenceEquals(other, Array.Empty<string>())) flags |= 4;
        if (ReferenceEquals(values, type.GetMethod("Values")!.Invoke(null, null)) &&
            ReferenceEquals(other, type.GetMethod("Octets")!.Invoke(null, null))) flags |= 8;
        return x ^ flags;
    }

    public static int Bounds(int x)
    {
        var bytes = Array.Empty<byte>();
        var values = Array.Empty<int>();
        int flags = 0;
        try { bytes[0] = 1; }
        catch (IndexOutOfRangeException) { flags |= 1; }
        try { _ = values[0]; }
        catch (IndexOutOfRangeException) { flags |= 2; }
        if (!ReferenceEquals(bytes, new byte[0]) && !ReferenceEquals(values, new int[0])) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(bytes, Array.Empty<byte>()) && ReferenceEquals(values, Array.Empty<int>())) flags |= 8;
        return x ^ flags;
    }

    public static int RejectBytes(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var item = Open(owner).GetMethod("LocalOctets")!.Invoke(null, null);
        owner.Unload();
        return ReferenceEquals(item, Array.Empty<byte>()) ? x : x ^ 15;
    }

    public static int RejectInts(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var item = Open(owner).GetMethod("LocalValues")!.Invoke(null, null);
        owner.Unload();
        return ReferenceEquals(item, Array.Empty<int>()) ? x : x ^ 15;
    }

    public static int Cross(int x)
    {
        var a = new AssemblyLoadContext("first", true);
        var b = new AssemblyLoadContext("second", true);
        var first = Open(a);
        var second = Open(b);
        var other = first.GetMethod("Shared")!.Invoke(null, null);
        int flags = ReferenceEquals(other, Array.Empty<object>()) ? 1 : 0;
        if (ReferenceEquals(second.GetMethod("Shared")!.Invoke(null, null), other)) flags |= 2;
        var words = first.GetMethod("Words")!.Invoke(null, null);
        if (ReferenceEquals(words, Array.Empty<string>()) && !ReferenceEquals(words, other)) flags |= 4;
        a.Unload();
        b.Unload();
        GC.Collect();
        if (ReferenceEquals(first.GetMethod("Shared")!.Invoke(null, null), other)) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Isolated(int x)
    {
        var a = new AssemblyLoadContext("same", true);
        var firstType = Open(a);
        var first = firstType.GetMethod("Hold")!;
        var firstLong = firstType.GetMethod("LongValues")!;
        var shared = firstLong.Invoke(null, null);
        int flags = (int)first.Invoke(null, new object[] { x })! == (x ^ 1) &&
            ReferenceEquals(shared, Source<long>()) ? 1 : 0;
        var b = new AssemblyLoadContext("same", true);
        var secondType = Open(b);
        var second = secondType.GetMethod("Hold")!;
        var secondLong = secondType.GetMethod("LongValues")!;
        if ((int)second.Invoke(null, new object[] { x })! == (x ^ 1) &&
            ReferenceEquals(shared, secondLong.Invoke(null, null))) flags |= 2;
        a.Unload();
        b.Unload();
        GC.Collect();
        if ((int)first.Invoke(null, new object[] { x })! == (x ^ 2) &&
            ReferenceEquals(shared, firstLong.Invoke(null, null))) flags |= 4;
        if ((int)second.Invoke(null, new object[] { x })! == (x ^ 2) &&
            ReferenceEquals(shared, secondLong.Invoke(null, null))) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Drain()
    {
        for (int i = 0; i < 4; i++)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        int count = 0;
        foreach (var item in AppDomain.CurrentDomain.GetAssemblies())
            if (item.FullName == "ArrayPeer, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null") count++;
        return count;
    }

    public static int Reload(int x)
    {
        int count = Drain();
        int flags = Isolated(x) == (x ^ 15) ? 1 : 0;
        if (Drain() == count) flags |= 2;
        if (Isolated(x) == (x ^ 15)) flags |= 4;
        if (Drain() == count) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int NamedPeer(int x)
    {
        var a = new AssemblyLoadContext("named", true);
        var b = new AssemblyLoadContext("named", true);
        var first = Open(a).GetMethod("HoldNamed")!;
        var second = Open(b).GetMethod("HoldNamed")!;
        int flags = (int)first.Invoke(null, new object[] { x })! == (x ^ 13) ? 1 : 0;
        if ((int)second.Invoke(null, new object[] { x })! == (x ^ 13)) flags |= 2;
        a.Unload();
        b.Unload();
        GC.Collect();
        if ((int)first.Invoke(null, new object[] { x })! == (x ^ 14)) flags |= 4;
        if ((int)second.Invoke(null, new object[] { x })! == (x ^ 14)) flags |= 8;
        return x ^ flags;
    }

    public static int NamedReload(int x)
    {
        int count = Drain();
        int flags = NamedPeer(x) == (x ^ 15) ? 1 : 0;
        if (Drain() == count) flags |= 2;
        if (NamedPeer(x) == (x ^ 15)) flags |= 4;
        if (Drain() == count) flags |= 8;
        return x ^ flags;
    }

    public static int RejectNamed(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var item = Open(owner).GetMethod("Erased")!.Invoke(null, null);
        owner.Unload();
        return ReferenceEquals(item, Array.Empty<Marker>()) ? x : x ^ 15;
    }

    public static int RejectText(int x)
    {
        var owner = new AssemblyLoadContext("fresh", true);
        var item = Open(owner).GetMethod("LocalWords")!.Invoke(null, null);
        owner.Unload();
        return ReferenceEquals(item, Array.Empty<string>()) ? x : x ^ 15;
    }

    public static int Reject(int x)
    {
        var owner = new AssemblyLoadContext("fresh", true);
        var item = Open(owner).GetMethod("Fresh")!.Invoke(null, null);
        owner.Unload();
        return ReferenceEquals(item, Array.Empty<object>()) ? x : x ^ 15;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Console.WriteLine(Named(0));
        Console.WriteLine(Closed(0));
        Console.WriteLine(Nested(0));
        Console.WriteLine(Interface(0));
        Console.WriteLine(NamedFault(0));
        Console.WriteLine(ReferenceArgs(0));
        Console.WriteLine(NamedPeer(0));
        Console.WriteLine(NamedReload(0));
        Console.WriteLine(RejectNamed(0));
        Console.WriteLine(Wides(0));
        Console.WriteLine(Narrows(0));
        Console.WriteLine(Medium(0));
        Console.WriteLine(Repeat(0));
        Console.WriteLine(Owners(0));
        Console.WriteLine(Vectors(0));
        Console.WriteLine(Forwarded(0));
        Console.WriteLine(WidePeer(0));
        Console.WriteLine(RejectLongs(0));
        Console.WriteLine(Numeric(0));
        Console.WriteLine(Bounds(0));
        Console.WriteLine(RejectBytes(0));
        Console.WriteLine(RejectInts(0));
        Console.WriteLine(Cross(0));
        Console.WriteLine(Isolated(0));
        Console.WriteLine(Reload(0));
        Console.WriteLine(RejectText(0));
        Console.WriteLine(Reject(0));
    }
}
