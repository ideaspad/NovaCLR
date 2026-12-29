extern alias Old;
extern alias New;
using System;
using Before = Old::Contracts.Marker;
using After = New::Contracts.Marker;

public static class Alias
{
    public static int Shared(int x)
    {
        object[] a = Array.Empty<Before>();
        object[] b = Array.Empty<After>();
        int flags = ReferenceEquals(a, b) ? 1 : 0;
        if (a.GetType() == typeof(Before[]) && b.GetType() == typeof(After[])) flags |= 2;
        if (a is After[] && b is Before[]) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(a, Array.Empty<After>())) flags |= 8;
        return x ^ flags;
    }

    public static int Reversed(int x)
    {
        object[] b = Array.Empty<After>();
        object[] a = Array.Empty<Before>();
        int flags = ReferenceEquals(a, b) ? 1 : 0;
        if (b.GetType() == typeof(Before[]) && a.GetType() == typeof(After[])) flags |= 2;
        if (b is After[] && a is Before[]) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(b, Array.Empty<Before>())) flags |= 8;
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Console.WriteLine(Shared(0));
        Console.WriteLine(Reversed(0));
    }
}
