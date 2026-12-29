using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Loader
{
    private static Assembly Read(AssemblyLoadContext owner, string name)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Type Open(AssemblyLoadContext owner)
    {
        Read(owner, "Owner.dll");
        Read(owner, "Bridge.dll");
        return Read(owner, "Redirect.dll").GetType("Redirect", true)!;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Pair(int x)
    {
        var a = new AssemblyLoadContext("peer", true);
        var b = new AssemblyLoadContext("peer", true);
        var first = Open(a).GetMethod("Hold")!;
        var second = Open(b).GetMethod("Hold")!;
        int flags = (int)first.Invoke(null, new object[] { x })! == (x ^ 7) ? 1 : 0;
        if ((int)second.Invoke(null, new object[] { x })! == (x ^ 7)) flags |= 2;
        a.Unload();
        b.Unload();
        GC.Collect();
        if ((int)first.Invoke(null, new object[] { x })! == (x ^ 15)) flags |= 4;
        if ((int)second.Invoke(null, new object[] { x })! == (x ^ 15)) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        int count = 0;
        foreach (var item in AppDomain.CurrentDomain.GetAssemblies())
        {
            if (item.FullName == "Redirect, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null") count++;
            if (item.FullName == "Bridge, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null") count++;
            if (item.FullName == "Owner, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null") count++;
        }
        return count;
    }

    public static int Reload(int x)
    {
        int count = Drain();
        int flags = Pair(x) == (x ^ 15) ? 1 : 0;
        if (Drain() == count) flags |= 2;
        if (Pair(x) == (x ^ 15)) flags |= 4;
        if (Drain() == count) flags |= 8;
        return x ^ flags;
    }

    public static int Reject(int x)
    {
        var a = new AssemblyLoadContext("first", true);
        var item = Open(a).GetMethod("Values")!.Invoke(null, null);
        a.Unload();
        return ReferenceEquals(item, Array.Empty<object>()) ? x : x ^ 15;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Console.WriteLine(Reload(0));
        Console.WriteLine(Reject(0));
    }
}
