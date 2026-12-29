using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

#if MIXED
public sealed class Reversed<X, Y> : Projected.Channel<Y, X>
{
    public int[] Values;

    public Reversed(X item, Y key) : base(key, item, 0)
    {
        Values = new int[1];
        Values[0] = 7;
    }

    public override B Pick<A, B>(A marker, B first, B last)
    {
        Mode = Values[0];
        return base.Pick<A, B>(marker, first, last);
    }
}
#endif

public static class ClosedInterfaces
{
    private const string Pair = "Depot.Hub+IPair`2";
    private const string Tag = "Depot.Hub+ITag`1";
    private const string Box = "Depot.Hub+Box`1";
    private const string First = "Ports, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Later = "Ports, Version=2.2.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Routes = "Routes, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null";

    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int Identity(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var relay = body.GetType("Freight.Relay", true)!;
        var ids = relay.GetInterfaces();
        int flags = ids.Length == 4 && ids[0] != ids[1] && ids[0] == relay.GetInterfaces()[0] ? 1 : 0;
        if (ids[0] == body.ManifestModule.ResolveType(Tokens.Relay0) &&
            ids[1] == body.ManifestModule.ResolveType(Tokens.Relay1)) flags |= 2;
        if (ids[0].MetadataToken == head.GetType(Pair)!.MetadataToken && ids[1].Assembly == head &&
            ids[0].Module == head.ManifestModule && ids[0] != head.GetType(Pair)) flags |= 4;
        if (ids[0].IsGenericType && ids[0].IsConstructedGenericType && !ids[0].IsGenericTypeDefinition &&
            !ids[0].ContainsGenericParameters && !ids[0].IsTypeDefinition && ids[0].IsInterface) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Names(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "Later.dll");
        var body = Read(owner, "Routes.dll");
        var ids = body.GetType("Freight.Relay")!.GetInterfaces();
        int flags = ids[0].Name == "IPair`2" && ids[0].Namespace == "Depot" &&
            ids[0].DeclaringType == head.GetType("Depot.Hub") ? 1 : 0;
        if (ids[0].FullName == Pair + "[[Depot.Cargo, " + Later + "],[Freight.Note, " + Routes + "]]") flags |= 2;
        if (ids[1].AssemblyQualifiedName == Pair + "[[Freight.Note, " + Routes +
            "],[Depot.Cargo, " + Later + "]], " + Later) flags |= 4;
        if (ids[3].FullName == Tag + "[[Freight.Note[], " + Routes + "]]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Lookup(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        _ = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var type = body.GetType("Freight.Relay")!;
        var ids = type.GetInterfaces();
        int flags = type.GetInterface("Depot.IBox`1") == ids[2] && type.GetInterface("IBox") == null ? 1 : 0;
        if (type.GetInterface("Depot.itag`1", true) == ids[3] && type.GetInterface("ITag`1") == ids[3]) flags |= 2;
        try { _ = type.GetInterface("IPair`2"); }
        catch (AmbiguousMatchException) { flags |= 4; }
        if (ids[2].GetInterfaces().Length == 1 && ids[2].GetInterfaces()[0] == ids[3]) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Substitute(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var first = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var relay = body.GetType("Freight.Relay")!.GetInterfaces();
        var child = body.GetType("Freight.Adapter")!.GetInterfaces();
        var alias = body.GetType("Freight.Alias")!.GetInterfaces();
        int flags = child.Length == 2 && child[0] == relay[1] && child[1] == relay[3] ? 1 : 0;
        if (alias[0] == first.GetType("Depot.Basic")!.GetInterfaces()[0] && alias[1] == child[0]) flags |= 2;
        if (alias[0] != child[1] && alias[0].GetInterfaces().Length == 0) flags |= 4;
        if (child[1] == body.ManifestModule.ResolveType(Tokens.Relay3) &&
            child[0] == body.ManifestModule.ResolveType(Tokens.Alias1)) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Visibility(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var image = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var contract = body.GetType("Freight.Concealed")!.GetInterfaces()[0];
        int flags = contract.IsNestedPublic && contract.IsInterface && !contract.IsVisible ? 1 : 0;
        if (contract.IsCollectible && contract.Assembly == image && contract.MetadataToken == image.GetType(Tag)!.MetadataToken)
            flags |= 2;
        var vector = contract.MakeArrayType();
        if (!vector.IsVisible && vector.IsArray && vector.GetElementType() == contract) flags |= 4;
        if (vector.Name == "ITag`1[]" && vector.FullName == Tag + "[[Freight.Secret, " + Routes + "]][]" &&
            vector.Assembly == image) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Independent(int x)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        var first = Read(left, "First.dll");
        var second = Read(right, x < 0 ? "First.dll" : "Later.dll");
        var a = Read(left, "Routes.dll");
        var b = Read(right, "Routes.dll");
        Type[] before, after;
        using (left.EnterContextualReflection())
        {
            before = a.GetType("Freight.Adapter")!.GetInterfaces();
            after = b.GetType("Freight.Adapter")!.GetInterfaces();
        }
        int flags = before[0] != after[0] && before[1] != after[1] ? 1 : 0;
        if (before[0].Assembly == first && after[0].Assembly == second && before[0].Module != after[0].Module)
            flags |= 2;
        if (before[0] == a.ManifestModule.ResolveType(Tokens.Relay1) &&
            after[0] == b.ManifestModule.ResolveType(Tokens.Relay1)) flags |= 4;
        if (before[1].FullName == after[1].FullName && after[1].Assembly.FullName == (x < 0 ? First : Later))
            flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    public static int Retry(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var body = Read(owner, "Routes.dll");
        int flags = body.GetType("Freight.Relay") == null ? 1 : 0;
        try { _ = body.GetType("Freight.Adapter", true); }
        catch (FileNotFoundException) { flags |= 2; }
        var head = Read(owner, x < 0 ? "First.dll" : "Later.dll");
        if (x < 0)
        {
            var type = body.GetType("Freight.Adapter", true)!;
            if (type.GetInterfaces()[0] == body.ManifestModule.ResolveType(Tokens.Relay1)) flags |= 4;
            if (body.GetType("Freight.Relay", true)!.GetInterfaces()[0].Assembly == head) flags |= 8;
        }
        else
        {
            if (body.GetType("Freight.Relay") == null && head.GetType(Tag) != null) flags |= 4;
            try { _ = body.GetType("Freight.Adapter", true); }
            catch (FileNotFoundException) { flags |= 8; }
        }
        owner.Unload();
        return x ^ flags;
    }

    public static int Arguments(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "Later.dll");
        var body = Read(owner, "Routes.dll");
        var ids = body.GetType("Freight.Relay")!.GetInterfaces();
        var a = ids[0].GetGenericArguments();
        var b = ids[1].GenericTypeArguments;
        int flags = a.Length == 2 && b.Length == 2 && a[0] == b[1] && a[1] == b[0] ? 1 : 0;
        if (a[0] == head.GetType("Depot.Cargo") && a[1] == body.GetType("Freight.Note") &&
            a[0].Assembly == head && a[1].Assembly == body) flags |= 2;
        if (ids[0].GetGenericTypeDefinition() == head.GetType(Pair) && ids[1].GetGenericTypeDefinition() ==
            ids[0].GetGenericTypeDefinition()) flags |= 4;
        a[0] = null!;
        if (ids[0].GenericTypeArguments[0] == b[1] && a[0] == null &&
            ids[3].GetGenericArguments()[0] == b[0].MakeArrayType()) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int GenericBase(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var closed = body.ManifestModule.ResolveType(Tokens.AdapterBase);
        var derived = body.GetType("Freight.Adapter")!;
        int flags = closed.IsGenericType && !closed.IsGenericTypeDefinition && closed.IsConstructedGenericType ? 1 : 0;
        if (closed.GetGenericTypeDefinition() == head.GetType("Depot.Stamped`1") &&
            closed.GetGenericArguments()[0] == body.GetType("Freight.Note")) flags |= 2;
        var all = closed.GetInterfaces();
        if (all.Length == 2 && all[0] == derived.GetInterfaces()[0] && all[1] == derived.GetInterfaces()[1])
            flags |= 4;
        if (all[0].GetGenericArguments()[0] == closed.GenericTypeArguments[0] &&
            all[1].GetGenericArguments()[0].GetElementType() == closed.GenericTypeArguments[0]) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Environments(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var head = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var one = body.ManifestModule.ResolveType(Tokens.AdapterBase);
        var two = body.ManifestModule.ResolveType(Tokens.AlternateBase);
        var a = one.GetInterfaces();
        var b = two.GetInterfaces();
        int flags = one != two && one.GetGenericTypeDefinition() == two.GetGenericTypeDefinition() ? 1 : 0;
        if (a[0] != b[0] && a[1] != b[1] && a[0] == one.GetInterfaces()[0] &&
            b[1] == body.GetType("Freight.Alternate")!.GetInterfaces()[1]) flags |= 2;
        if (a[0].GenericTypeArguments[0] == body.GetType("Freight.Note") &&
            b[0].GenericTypeArguments[0] == head.GetType("Depot.Cargo")) flags |= 4;
        if (a[1].GenericTypeArguments[0] != b[1].GenericTypeArguments[0] &&
            b[1].GenericTypeArguments[0] == head.GetType("Depot.Cargo[]")) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Ranks(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var ids = body.GetType("Freight.Ranks")!.GetInterfaces();
        int flags = ids.Length == 4 && ids[0].GetGenericArguments()[0] == typeof(int) ? 1 : 0;
        if (ids[0].GetInterfaces()[0] == ids[1] && ids[1].GenericTypeArguments[0] == typeof(int[])) flags |= 2;
        if (ids[2].GenericTypeArguments[0] == typeof(int[,]) && ids[3].GenericTypeArguments[0] == typeof(long[]))
            flags |= 4;
        if (ids[2].FullName == Tag + "[[System.Int32[,], System.Private.CoreLib, Version=10.0.0.0, " +
            "Culture=neutral, PublicKeyToken=7cec85d7bea7798e]]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Matrix(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "Later.dll");
        var body = Read(owner, "Routes.dll");
        var ids = body.GetType("Freight.Matrix")!.GetInterfaces();
        var a = ids[0].GetGenericArguments()[0];
        var b = ids[1].GenericTypeArguments[0];
        int flags = ids.Length == 2 && a == head.GetType("Depot.Cargo[,]") && b == body.GetType("Freight.Note[][]") ? 1 : 0;
        if (a.GetArrayRank() == 2 && a.GetElementType()!.Assembly == head && b.GetArrayRank() == 1) flags |= 2;
        if (b.GetElementType() == body.GetType("Freight.Note")!.MakeArrayType() &&
            ids[1].GetGenericTypeDefinition() == head.GetType(Tag)) flags |= 4;
        if (ids[0].AssemblyQualifiedName == Tag + "[[Depot.Cargo[,], " + Later + "]], " + Later &&
            ids[1].FullName == Tag + "[[Freight.Note[][], " + Routes + "]]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Nested(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var ids = body.GetType("Freight.Nested")!.GetInterfaces();
        var first = ids[0].GetGenericArguments()[0];
        var pair = ids[1].GenericTypeArguments;
        int flags = first == pair[1] && first != pair[0] && first.GetGenericTypeDefinition() == head.GetType(Box) ? 1 : 0;
        if (first.GenericTypeArguments[0] == body.GetType("Freight.Note") &&
            pair[0].GenericTypeArguments[0] == head.GetType("Depot.Cargo")) flags |= 2;
        if (first.DeclaringType == head.GetType("Depot.Hub") && first.Assembly == head &&
            first.IsVisible && first.IsGenericType) flags |= 4;
        if (ids[0].FullName == Tag + "[[" + Box + "[[Freight.Note, " + Routes + "]], " + First + "]]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Scalars(int x)
    {
        var owner = new AssemblyLoadContext("port", true);
        var head = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var ids = body.GetType("Freight.Scalars")!.GetInterfaces();
        var args = ids[0].GetGenericArguments();
        int flags = args.Length == 2 && args[0] == typeof(int) && args[1] == typeof(string) ? 1 : 0;
        if (ids[1].GenericTypeArguments[0] == args[0] && ids[1].GetGenericTypeDefinition() == head.GetType(Tag))
            flags |= 2;
        if (ids[0].GetGenericTypeDefinition() == head.GetType(Pair) && !ids[0].ContainsGenericParameters) flags |= 4;
        if (ids[1].FullName == Tag + "[[System.Int32, System.Private.CoreLib, Version=10.0.0.0, " +
            "Culture=neutral, PublicKeyToken=7cec85d7bea7798e]]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int n = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == First || image.FullName == Later || image.FullName == Routes) ++n;
        return n;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Count();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type Keep(string file)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, file);
        var body = Read(owner, "Routes.dll");
        var contract = body.GetType("Freight.Adapter")!.GetInterfaces()[0];
        owner.Unload();
        return contract;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Check(int before)
    {
        var a = Keep("First.dll");
        int flags = Drain() == before + 2 ? 1 : 0;
        var b = Keep("Later.dll");
        if (Drain() == before + 4 && a != b && a.GetGenericArguments()[0] != b.GenericTypeArguments[0]) flags |= 2;
        if (a.GetGenericArguments()[1].Assembly.FullName == First && b.GetGenericArguments()[1].Assembly.FullName == Later &&
            a.GetGenericArguments()[0].Assembly.ManifestModule.ResolveType(Tokens.Relay1) == a) flags |= 4;
        return flags;
    }

    public static int Lifetime(int x)
    {
        int before = Drain();
        int flags = Check(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type HoldNested()
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var body = Read(owner, "Routes.dll");
        var contract = body.GetType("Freight.Nested")!.GetInterfaces()[1];
        owner.Unload();
        return contract;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectArguments(int before)
    {
        var args = HoldNested().GetGenericArguments();
        args[0] = null!;
        int flags = Drain() == before + 2 && args[0] == null ? 1 : 0;
        if (args[1].Assembly.FullName == First && args[1].GenericTypeArguments[0].Assembly.FullName == Routes)
            flags |= 2;
        var body = args[1].GetGenericArguments()[0].Assembly;
        if (body.ManifestModule.ResolveType(Tokens.Nested0).GetGenericArguments()[0] == args[1]) flags |= 4;
        return flags;
    }

    public static int ArgumentRoot(int x)
    {
        int before = Drain();
        int flags = InspectArguments(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

#if MIXED
    private static Func<string, int, int, int>? listener;

    public static int CrossImage(int x)
    {
        var owner = new AssemblyLoadContext("imports", true);
        var image = Read(owner, "Copy.dll");
        var faces = image.GetType("Depot.Seat", true)!.GetInterfaces();
        var route = faces[0].GetGenericArguments();
        var branch = faces[1].GenericTypeArguments;
        int flags = route[0] == typeof(string) && route[1] == typeof(int) &&
                    branch[0] == route[1] && branch[1] == route[0] ? 1 : 0;
        var leaf = new Reversed<string, int>("saved", x);
        Projected.Channel<int, string> parent = leaf;
        Projected.IBranch<int, string> contract = leaf;
        listener = contract.Pick<string, int>;
        Func<string, int, int, int> same = parent.Pick<string, int>;
        if (listener == same) flags |= 2;
        owner.Unload();
        try { return FailureLibrary.Text(x); }
        catch (InvalidOperationException error)
        {
            if (error.Message == "library state" && error.HResult == unchecked((int)0x80131509)) flags |= 4;
        }
        GC.Collect();
        if (listener("after", ~x, x) == x && faces[1].GetGenericTypeDefinition().Assembly == image) flags |= 8;
        return x ^ flags;
    }

    public static int Retained(int x)
    {
        int flags = 0;
        try
        {
            try { return FailureLibrary.Default(x); }
            finally
            {
                GC.Collect();
                if (listener!("during", ~x, x) == x) flags |= 1;
            }
        }
        catch (InvalidOperationException error)
        {
            if (error.HResult == unchecked((int)0x80131509)) flags |= 2;
        }
        if (FailureLibrary.Next(x) == unchecked(3 * x - 11)) flags |= 4;
        if (listener!("after", x, ~x) == ~x) flags |= 8;
        return x ^ flags;
    }
#endif

    public static void Main()
    {
#if MIXED
        string Site(string key, MethodBase method) => $"{key}\t{method.MetadataToken:X8}";
        File.WriteAllLines("mixed-sites.tsv", new[]
        {
            Site("CrossImage", typeof(ClosedInterfaces).GetMethod(nameof(CrossImage))!),
            Site("Retained", typeof(ClosedInterfaces).GetMethod(nameof(Retained))!),
            Site("Override", typeof(Reversed<,>).GetMethod("Pick")!),
            Site("Base", typeof(Projected.Channel<,>).GetMethod("Pick")!),
            Site("Text", typeof(FailureLibrary).GetMethod("Text")!),
            Site("Default", typeof(FailureLibrary).GetMethod("Default")!),
            Site("Empty", typeof(InvalidOperationException).GetConstructor(Type.EmptyTypes)!),
            Site("Message", typeof(InvalidOperationException).GetConstructor(new[] { typeof(string) })!),
        });
#endif
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[]
#if MIXED
                 { CrossImage, Retained })
#else
                 { Identity, Names, Lookup, Substitute, Visibility, Independent, Retry, Arguments, GenericBase,
                   Environments, Ranks, Matrix,
                   Nested, Scalars, Lifetime, ArgumentRoot })
#endif
        {
            Console.Write("ClosedInterfaces\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
