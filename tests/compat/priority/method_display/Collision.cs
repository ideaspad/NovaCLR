using System;
using System.Reflection;
using System.Runtime.Loader;

public static class Collision
{
    private const BindingFlags Exact = BindingFlags.Public | BindingFlags.Instance | BindingFlags.ExactBinding;
    private const int HResult = unchecked((int)0x8000211D);

    private static Assembly Open(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Duplicates.dll")!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Type[] Forms(Assembly image) =>
        image.GetType("Yard.Closed")!.GetInterfaces()[0].GetGenericArguments();

    public static int Method(int x)
    {
        var owner = new AssemblyLoadContext("collision", true);
        var forms = Forms(Open(owner));
        var pair = forms[0];
        var a = pair.GetGenericArguments();
        int flags = 0;
        try { _ = pair.GetMethod("Head", new[] { a[0] }); }
        catch (ArgumentException) { return x; }
        catch (AmbiguousMatchException ex)
        {
            if (ex.GetType() == typeof(AmbiguousMatchException) && ex.GetType() != typeof(SystemException)
                && ex.GetType().Namespace == "System.Reflection" && ex.GetType().Name == "AmbiguousMatchException"
                && ex.HResult == HResult && ex.InnerException == null) flags |= 1;
            if (ex.Message == "Ambiguous match found for 'Yard.Pair`2[Yard.A,Yard.A] Void Head(Yard.A)'.") flags |= 2;
        }
        int exact = 0;
        try
        {
            _ = pair.GetMethod("Head", BindingFlags.Public | BindingFlags.Static | BindingFlags.ExactBinding,
                               new[] { a[0] });
        }
        catch (AmbiguousMatchException ex) { if (ex.HResult == HResult) exact = 1; }
        var b = forms[1].GetGenericArguments();
        if (exact == 1 && forms[1].GetMethod("Head", new[] { b[0] }) != forms[1].GetMethod("Head", new[] { b[1] }))
            flags |= 4;
        if (pair.GetMethod("Head", new[] { b[1] }) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Constructor(int x)
    {
        var owner = new AssemblyLoadContext("collision", true);
        var forms = Forms(Open(owner));
        var pair = forms[0];
        var args = pair.GetGenericArguments();
        int flags = 0;
        try { _ = pair.GetConstructor(args); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.GetType() == typeof(AmbiguousMatchException) && ex.GetType() != typeof(Exception)
                && ex.GetType().FullName == "System.Reflection.AmbiguousMatchException"
                && ex.GetType().MetadataToken == typeof(AmbiguousMatchException).MetadataToken
                && ex.GetType().MetadataToken != typeof(SystemException).MetadataToken
                && ex.HResult == HResult && ex.InnerException == null) flags |= 1;
            if (ex.Message == "Ambiguous match found for 'Yard.Pair`2[Yard.A,Yard.A] Void .ctor(Yard.A, Yard.A)'.")
                flags |= 2;
        }
        try { _ = pair.GetConstructor(Exact, args); }
        catch (SystemException ex) { if (ex is AmbiguousMatchException && ex.HResult == HResult) flags |= 4; }
        var b = forms[1].GetGenericArguments();
        if (forms[1].GetConstructor(b) != forms[1].GetConstructor(new[] { b[1], b[0] })) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Specificity(int x)
    {
        var owner = new AssemblyLoadContext("collision", true);
        var image = Open(owner);
        var t = image.GetType("Yard.Cross")!;
        var args = Forms(image)[1].GetGenericArguments();
        int flags = 0;
        try { _ = t.GetMethod("Read", args); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Yard.Cross Int32 Read(Yard.A, System.Object)'.") flags |= 1;
        }
        try { _ = t.GetConstructor(args); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Yard.Cross Void .ctor(Yard.A, System.Object)'.") flags |= 2;
        }
        var first = new[] { args[0], typeof(object) };
        var second = new[] { typeof(object), args[1] };
        if (t.GetMethod("Read", first) != t.GetMethod("Read", second)) flags |= 4;
        var best = t.GetMethod("Write", args);
        if (best != null && best != t.GetMethod("Write", first) && best != t.GetMethod("Write", second)) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Identity(int x)
    {
        var owner = new AssemblyLoadContext("collision", true);
        var pair = Forms(Open(owner))[0];
        var args = pair.GetGenericArguments();
        int flags = 0;
        Exception? saved = null;
        try
        {
            try { _ = pair.GetMethod("Send", args); }
            catch (AmbiguousMatchException ex)
            {
                saved = ex;
                flags |= 1;
                throw;
            }
        }
        catch (SystemException ex)
        {
            GC.Collect();
            if (saved == ex && ex is AmbiguousMatchException && ex.HResult == HResult) flags |= 2;
        }
        try { _ = pair.GetMethod("Send", args); }
        catch (AmbiguousMatchException ex)
        {
            if (saved != ex && ex.Message == saved!.Message) flags |= 4;
        }
        if (pair.GetMethod("Send", new[] { typeof(string) }) != null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Arrays(int x)
    {
        var owner = new AssemblyLoadContext("collision", true);
        var image = Open(owner);
        var pairs = image.GetType("Yard.Nested")!.GetInterfaces()[0].GetGenericArguments();
        var vectors = image.GetType("Yard.Vectors")!.GetInterfaces()[0].GetGenericArguments();
        int flags = 0;
        try { _ = pairs[0].GetMethod("交换", new[] { vectors[0] }); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Yard.Pair`2[Yard.Outer+Node,Yard.Outer+Node] Node 交换(Node[])'.")
                flags |= 1;
        }
        try { _ = pairs[1].GetMethod("交换", new[] { vectors[1] }); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Yard.Pair`2[System.Int32,System.Int32] Int32 交换(Int32[])'.")
                flags |= 2;
        }
        if (pairs[0].GetMethod("交换", new[] { vectors[1] }) == null) flags |= 4;
        if (pairs[1].GetMethod("交换", new[] { vectors[0] }) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Interfaces(int x)
    {
        var owner = new AssemblyLoadContext("collision", true);
        var image = Open(owner);
        var routes = image.GetType("Yard.Routes")!.GetInterfaces()[0].GetGenericArguments();
        var types = routes[1].GetGenericArguments();
        var a = new[] { types[0] };
        var b = new[] { types[1] };
        int flags = 0;
        try { _ = routes[0].GetMethod("Visit", a); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.HResult == HResult &&
                ex.Message == "Ambiguous match found for 'Yard.IRoute`2[Yard.A,Yard.A] Void Visit(Yard.A)'.") flags |= 1;
        }
        if (routes[0].GetMethod("Visit", BindingFlags.Public | BindingFlags.Static, a) == null) flags |= 2;
        if (routes[0].GetMethod("Visit", b) == null) flags |= 4;
        if (routes[1].GetMethod("Visit", a) != routes[1].GetMethod("Visit", b)) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[] { Method, Constructor, Specificity, Identity, Arrays, Interfaces })
        {
            Console.Write("Collision\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
