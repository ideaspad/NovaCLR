using System;
using Contracts;

#if DIRECT
public static class Direct
#else
public static class Redirect
#endif
{
    private static object[]? saved;
    private static T[] Read<T>() where T : class => Array.Empty<T>();

    public static int Warm(int x) => x ^ Array.Empty<Marker>().Length;
    public static int OtherWarm(int x) => x ^ Array.Empty<Other>().Length;
    public static int FlagWarm(int x) => x ^ Array.Empty<IFlag>().Length;
    public static object[] Values() => Array.Empty<Marker>();

    public static int Hold(int x)
    {
        object[] items = Array.Empty<Marker>();
        int flags = items.Length == 0 && ReferenceEquals(items, Array.Empty<Marker>()) ? 1 : 0;
        if (!ReferenceEquals(items, Array.Empty<Other>())) flags |= 2;
        if (!ReferenceEquals(items, Array.Empty<object>())) flags |= 4;
        if (saved == null) saved = items;
        else if (ReferenceEquals(saved, items)) flags |= 8;
        return x ^ flags;
    }

    public static int Distinct(int x)
    {
        var a = Array.Empty<Marker>();
        var b = Array.Empty<Other>();
        var c = Array.Empty<IFlag>();
        int flags = a.Length + b.Length + c.Length == 0 ? 1 : 0;
        if (!ReferenceEquals(a, b) && !ReferenceEquals(b, c) && !ReferenceEquals(a, c)) flags |= 2;
        if (a.GetType() == typeof(Marker[]) && b.GetType() == typeof(Other[])) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(a, Array.Empty<Marker>()) && ReferenceEquals(c, Array.Empty<IFlag>())) flags |= 8;
        return x ^ flags;
    }

    public static int Bounds(int x)
    {
        object[] items = Array.Empty<Marker>();
        int flags = items is Marker[] && items is not Other[] ? 1 : 0;
        try { items[0] = new object(); }
        catch (IndexOutOfRangeException) { flags |= 2; }
        GC.Collect();
        if (ReferenceEquals(items, Array.Empty<Marker>())) flags |= 4;
        if (items.GetType() == typeof(Marker[])) flags |= 8;
        return x ^ flags;
    }

    public static int Generic(int x)
    {
        var a = Read<Marker>();
        var b = Read<Other>();
        int flags = ReferenceEquals(a, Array.Empty<Marker>()) ? 1 : 0;
        if (ReferenceEquals(b, Array.Empty<Other>())) flags |= 2;
        if (a.GetType() == typeof(Marker[]) && !ReferenceEquals(a, b)) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(a, Read<Marker>())) flags |= 8;
        return x ^ flags;
    }
}
