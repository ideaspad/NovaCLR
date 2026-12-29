using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class ReturnedTypes
{
    private const string First = "Parcel, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Later = "Parcel, Version=2.2.0.0, Culture=neutral, PublicKeyToken=null";

    private static Type[] Make(int length) => new Type[length];

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type[] Relay(Type[] array, int depth) =>
        depth == 0 ? array : Relay(array, depth - 1);

    private static Type[] Select(Type[] a, Type[] b, int x) => x < 0 ? a : b;
    private static Type[] Filled() => new[] { typeof(int), typeof(string), typeof(int[]) };

    public static int Alias(int x)
    {
        var a = Filled();
        var b = Filled();
        var copy = Relay(Select(a, b, x), 4);
        int flags = a != b && copy == (x < 0 ? a : b) ? 1 : 0;
        if (copy.Length == 3 && copy[0] == typeof(int) && copy[2] == typeof(int[])) flags |= 2;
        copy[1] = typeof(long);
        if ((x < 0 ? a : b)[1] == typeof(long) && (x < 0 ? b : a)[1] == typeof(string)) flags |= 4;
        Relay(copy, 2)[0] = null!;
        if (copy[0] == null && Relay(copy, 0) == copy) flags |= 8;
        return x ^ flags;
    }

    private static Type[] None() => null!;

    public static int Edges(int x)
    {
        var a = Make(0);
        var b = Relay(Make(0), 3);
        int flags = a != b && a.Length == 0 && b.Length == 0 ? 1 : 0;
        if (None() == null && Relay(None(), 2) == null) flags |= 2;
        try { _ = Relay(None(), 1).Length; }
        catch (NullReferenceException) { flags |= 4; }
        try { _ = Make(-1); }
        catch (OverflowException) { flags |= 8; }
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type[] Finish(Type[] a, int index)
    {
        try
        {
            a[index] = typeof(int);
            return a;
        }
        finally
        {
            a[0] = typeof(string);
        }
    }

    public static int Recovery(int x)
    {
        var original = Make(2);
        int flags = 0;
        try { _ = Finish(original, x < 0 ? -1 : 2); }
        catch (IndexOutOfRangeException) { flags |= 1; }
        if (original[0] == typeof(string) && original[1] == null) flags |= 2;
        var after = Relay(Finish(original, 1), 2);
        if (after == original && after[0] == typeof(string) && after[1] == typeof(int)) flags |= 4;
        if (Finish(Make(1), 0)[0] == typeof(string)) flags |= 8;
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
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == First || image.FullName == Later) ++count;
        return count;
    }

    private static Assembly Read(AssemblyLoadContext owner, int version)
    {
        var stream = Assembly.GetExecutingAssembly()
            .GetManifestResourceStream(version < 0 ? "First.dll" : "Later.dll")!;
        var result = owner.LoadFromStream(stream);
        stream.Close();
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type[] Children(int version)
    {
        var owner = new AssemblyLoadContext("same-name", true);
        var image = Read(owner, version);
        var children = image.GetType("Cargo.Crate")!.GetNestedTypes();
        owner.Unload();
        return children;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type[] CheckStack(Type[] a, int expected, int actual)
    {
        if (expected != actual || Drain() != expected) return Make(0);
        return Relay(a, 2);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadStack(int before, int x)
    {
        // The caller must keep the first argument on its evaluation stack
        // while a later argument runs a full collection in a nested frame.
        var array = CheckStack(Children(x), before + 1, Drain());
        if (array.Length != 2) return 0;
        int flags = array[0].Name == "First" && array[1].Name == "Second" ? 1 : 0;
        if (array[0].Assembly == array[1].Assembly && array[0].Assembly.FullName == (x < 0 ? First : Later))
            flags |= 2;
        if (array[1].DeclaringType!.GetNestedTypes()[0] == array[0] && array[0].IsCollectible) flags |= 4;
        return flags;
    }

    public static int StackRoot(int x)
    {
        int before = Drain();
        int flags = ReadStack(before, x);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type[] Pair(int x)
    {
        var first = Children(-1);
        var other = Children(x);
        return new[] { first[0], other[0] };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Both(Type[] items, int before)
    {
        int flags = Drain() == before + 2 && items[0] != items[1] ? 1 : 0;
        if (items[0].Assembly != items[1].Assembly && items[0].MetadataToken == items[1].MetadataToken &&
            items[0].FullName == items[1].FullName) flags |= 2;
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int DropOne(int x, int before)
    {
        var array = Relay(Pair(x), 2);
        int flags = Both(array, before);
        Relay(array, 1)[0] = null!;
        if (Drain() == before + 1 && array[0] == null && array[1].Assembly.FullName == (x < 0 ? First : Later))
            flags |= 4;
        return flags;
    }

    public static int Collection(int x)
    {
        int before = Drain();
        int flags = DropOne(x, before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type[] Arguments(int x)
    {
        var owner = new AssemblyLoadContext("same-name", true);
        var image = Read(owner, x);
        var args = image.GetType("Cargo.Crate")!.GetInterfaces()[0].GetGenericArguments();
        args[1] = null!;
        owner.Unload();
        return Relay(args, 2);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Inspect(int x, int before)
    {
        var args = Arguments(x);
        int flags = Drain() == before + 1 && args.Length == 2 && args[1] == null ? 1 : 0;
        var image = args[0].Assembly;
        if (image.FullName == (x < 0 ? First : Later) &&
            args[0].GetGenericArguments()[0] == image.GetType("Cargo.Payload")) flags |= 2;
        var again = image.GetType("Cargo.Crate")!.GetInterfaces()[0].GenericTypeArguments;
        if (again != args && again[0] == args[0] && again[1] == image.GetType("Cargo.Payload[]")) flags |= 4;
        return flags;
    }

    public static int Reload(int x)
    {
        int before = Drain();
        int flags = Inspect(x, before);
        if (Drain() == before && Inspect(x < 0 ? 1 : -1, before) == 7 && Drain() == before) flags |= 8;
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[] { Alias, Edges, Recovery, StackRoot, Collection, Reload })
        {
            Console.Write("ReturnedTypes\t" + test.Method.Name);
            foreach (var input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
