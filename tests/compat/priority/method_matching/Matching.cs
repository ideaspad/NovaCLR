using System;
using System.Reflection;
using System.Runtime.Loader;

public static class Matching
{
    private const BindingFlags Static = BindingFlags.Public | BindingFlags.Static;
    private const BindingFlags Fold = Static | BindingFlags.IgnoreCase;
    private const BindingFlags Exact = Fold | BindingFlags.ExactBinding;
    private const int Ambiguous = unchecked((int)0x8000211D);

    private static Assembly Open(AssemblyLoadContext context)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Signatures.dll")!;
        var image = context.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Type[] Forms(Assembly image) =>
        image.GetType("Catalog.Cases")!.GetInterfaces()[0].GetGenericArguments();

    public static int Order(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var image = Open(context);
        var t = Forms(image)[0];
        var ab = t.GetGenericArguments();
        var ba = new[] { ab[1], ab[0] };
        var left = t.GetMethod("sENd", Exact, ab)!;
        var right = t.GetMethod("sENd", Exact, ba)!;
        int flags = left.Name == "Send" && right.Name == "SEND" && left.MetadataToken != right.MetadataToken ? 1 : 0;
        if (left.DeclaringType == t && right.ReflectedType == t && left.Module == image.ManifestModule) flags |= 2;
        if (t.GetMethod("SEND", Exact, ab) == left && t.GetMethod("send", Fold, ba) == right) flags |= 4;
        if (t.GetMethod("sENd", Static, ab) == null && t.GetMethod("Send", Static, ba) == null &&
            t.GetMethod("Send", Static, ab) == left) flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Scope(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var t = Forms(Open(context))[0];
        var ab = t.GetGenericArguments();
        var a = new[] { ab[0] };
        var b = new[] { ab[1] };
        var hidden = BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.IgnoreCase | BindingFlags.ExactBinding;
        var instance = BindingFlags.Public | BindingFlags.Instance | BindingFlags.IgnoreCase;
        int flags = t.GetMethod("send", Exact, a)!.Name == "Send" && t.GetMethod("send", Exact, b) == null ? 1 : 0;
        if (t.GetMethod("seND", hidden, b)!.Name == "SeNd" && t.GetMethod("SEND", hidden, a) == null) flags |= 2;
        if (t.GetMethod("SEND", instance, b)!.Name == "send" && t.GetMethod("SEND", instance, a) == null) flags |= 4;
        if (t.GetMethod("send", BindingFlags.IgnoreCase, a) == null &&
            t.GetMethod("send", Exact, new Type[0]) == null) flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Collision(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var forms = Forms(Open(context));
        var t = forms[0];
        var a = new[] { t.GetGenericArguments()[0] };
        int flags = 0;
        try { _ = t.GetMethod("Key", Exact, a); }
        catch (ArgumentException) { return x; }
        catch (AmbiguousMatchException ex)
        {
            if (ex.GetType() == typeof(AmbiguousMatchException) && ex.InnerException == null &&
                ex.HResult == Ambiguous &&
                ex.Message == "Ambiguous match found for 'Catalog.Route`2[Catalog.A,Catalog.B] System.String Key(Catalog.A)'.")
                flags |= 1;
        }
        if (t.GetMethod("Key", Static, a) != t.GetMethod("KEY", Static, a)) flags |= 2;
        var aa = forms[1].GetGenericArguments();
        try { _ = forms[1].GetMethod("send", Exact, aa); }
        catch (SystemException ex)
        {
            if (ex is AmbiguousMatchException && ex.HResult == Ambiguous &&
                ex.Message == "Ambiguous match found for 'Catalog.Route`2[Catalog.A,Catalog.A] Int32 Send(Catalog.A, Catalog.A)'.")
                flags |= 4;
        }
        if (t.GetMethod("send", Exact, aa) == null &&
            t.GetMethod("send", Exact, t.GetGenericArguments())!.Name == "Send") flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Conversion(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var t = Open(context).GetType("Catalog.Scalars")!;
        var types = new[] { typeof(short) };
        int flags = t.GetMethod("reaD", Exact, types) == null && t.GetMethod("reaD", Fold, types)!.Name == "Read" ? 1 : 0;
        types[0] = typeof(uint);
        if (t.GetMethod("READ", Exact, types) == null && t.GetMethod("Read", Fold, types)!.Name == "READ") flags |= 2;
        types[0] = typeof(double);
        if (t.GetMethod("read", Fold, types) == null && t.GetMethod("read", Exact, types) == null) flags |= 4;
        types[0] = typeof(long);
        if (t.GetMethod("rEad", Exact, types)!.Name == "READ" &&
            t.GetMethod("rEad", Exact, new[] { typeof(int) })!.Name == "Read") flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Reference(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var t = Forms(Open(context))[0];
        var ab = t.GetGenericArguments();
        int flags = t.GetMethod("ScAn", Exact, ab) == null ? 1 : 0;
        try { _ = t.GetMethod("ScAn", Fold, ab); }
        catch (AmbiguousMatchException ex) { if (ex.HResult == Ambiguous) flags |= 2; }
        if (t.GetMethod("Scan", Exact, new[] { typeof(object), ab[1] })!.Name == "SCAN") flags |= 4;
        if (t.GetMethod("SCAN", Exact, new[] { ab[0], typeof(object) })!.Name == "Scan") flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Retry(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var t = Forms(Open(context))[0];
        var args = t.GetGenericArguments();
        int flags = 0;
        try { _ = t.GetMethod(null!, Exact, args); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "name") flags |= 1; }
        try { _ = t.GetMethod("SEND", Exact, null!); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "types") flags |= 2; }
        args[0] = null!;
        try { _ = t.GetMethod("Missing", Fold, args); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "types") flags |= 4; }
        args[0] = t.GetGenericArguments()[0];
        if (t.GetMethod("SEND", Exact, args)!.Name == "Send") flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Unicode(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var t = Open(context).GetType("Catalog.Scalars")!;
        var args = new[] { typeof(int) };
        int flags = t.GetMethod("检查éCHO", Exact, args)!.Name == "检查Écho" ? 1 : 0;
        if (t.GetMethod("ΠΡΏΤΟ", Exact, args)!.Name == "Πρώτο") flags |= 2;
        if (t.GetMethod("K", Exact, args)!.Name == "k" && t.GetMethod("K", Static, args) == null) flags |= 4;
        if (t.GetMethod("lower", Exact, args) != null && t.GetMethod("", Fold, args) == null &&
            t.GetMethod("\U00010400", Exact, args) == null && t.GetMethod("检查é", Fold, args) == null) flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Empty(int x)
    {
        var context = new AssemblyLoadContext("catalog", true);
        var t = Open(context).GetType("Catalog.Scalars")!;
        var args = new Type[0];
        int flags = 0;
        try { _ = t.GetMethod("clear", Exact, args); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.HResult == Ambiguous && ex.Message == "Ambiguous match found for 'Catalog.Scalars Void Clear()'.")
                flags |= 1;
        }
        if (t.GetMethod("clear", Exact, new[] { typeof(int) }) == null) flags |= 2;
        if (t.GetMethod("clear", Static, args) == null) flags |= 4;
        if (t.GetMethod("Clear", Static, args) != t.GetMethod("CLEAR", Static, args)) flags |= 8;
        context.Unload();
        return x ^ flags;
    }

    public static int Identity(int x)
    {
        var first = new AssemblyLoadContext("catalog", true);
        var other = new AssemblyLoadContext("catalog", true);
        var a = Forms(Open(first))[0];
        var b = Forms(Open(other))[0];
        var left = a.GetGenericArguments();
        var right = b.GetGenericArguments();
        int flags = a.GetMethod("send", Exact, right) == null && b.GetMethod("SEND", Exact, left) == null ? 1 : 0;
        var m = a.GetMethod("seNd", Exact, left)!;
        var n = b.GetMethod("seNd", Exact, right)!;
        if (m != n && m.MetadataToken == n.MetadataToken && m.Module != n.Module) flags |= 2;
        right[1] = left[1];
        if (a.GetMethod("Send", Exact, right) == null && b.GetMethod("Send", Exact, right) == null) flags |= 4;
        right[1] = b.GetGenericArguments()[1];
        if (a.GetMethod("send", Fold, left) == m && b.GetMethod("send", Fold, right) == n) flags |= 8;
        first.Unload();
        other.Unload();
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[]
                 { Order, Scope, Collision, Conversion, Reference, Retry, Unicode, Empty, Identity })
        {
            Console.Write("Matching\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
