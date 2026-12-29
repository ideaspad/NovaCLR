using System;
using System.Reflection;
using System.Runtime.Loader;

public static class Arity
{
    private const BindingFlags Static = BindingFlags.Public | BindingFlags.Static;
    private const BindingFlags Exact = Static | BindingFlags.ExactBinding;
    private const BindingFlags Fold = Exact | BindingFlags.IgnoreCase;

    private static Assembly Open(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Choices.dll")!;
        var assembly = owner.LoadFromStream(stream);
        stream.Close();
        return assembly;
    }

    private static Type[] Forms(Assembly image) =>
        image.GetType("Catalog.Forms")!.GetInterfaces()[0].GetGenericArguments();

    public static int Select(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Forms(Open(owner))[0];
        var a = new[] { t.GetGenericArguments()[0] };
        var zero = t.GetMethod("Read", 0, a)!;
        var one = t.GetMethod("Read", 1, a)!;
        var two = t.GetMethod("Read", 2, Exact, a)!;
        int flags = zero != one && zero != two && one != two && one.MetadataToken != two.MetadataToken ? 1 : 0;
        if (zero == t.GetMethod("Read", 0, Exact, a) && one == t.GetMethod("Read", 1, Exact, a)) flags |= 2;
        if (two.DeclaringType == t && two.Name == "Read" && t.GetMethod("Read", 3, a) == null) flags |= 4;
        if (t.GetMethod("Read", int.MaxValue, a) == null && t.GetMethod("Read", 2, a) == two) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Order(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Forms(Open(owner))[0];
        var ab = t.GetGenericArguments();
        var ba = new[] { ab[1], ab[0] };
        var left = t.GetMethod("Read", 1, Exact, ab)!;
        var right = t.GetMethod("Read", 1, Exact, ba)!;
        int flags = left != right && left.MetadataToken != right.MetadataToken ? 1 : 0;
        if (t.GetMethod("Read", 0, ab) == null && t.GetMethod("Read", 2, ba) == null) flags |= 2;
        if (t.GetMethod("READ", 1, Fold, ab) == left && t.GetMethod("Read", 1, ba) == right) flags |= 4;
        ab[1] = ab[0];
        if (t.GetMethod("Read", 1, Exact, ab) == null && t.GetMethod("Read", 1, t.GetGenericArguments()) == left)
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Scope(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Forms(Open(owner))[0];
        var ab = t.GetGenericArguments();
        var a = new[] { ab[0] };
        var b = new[] { ab[1] };
        var hidden = BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.IgnoreCase;
        int flags = t.GetMethod("Read", 2, Fold, b)!.Name == "READ" && t.GetMethod("Read", 2, Exact, b) == null ? 1 : 0;
        if (t.GetMethod("Read", 3, Fold, a)!.Name == "read" && t.GetMethod("Read", 3, Fold, b) == null) flags |= 2;
        if (t.GetMethod("Visit", 1, a) != null && t.GetMethod("Visit", 1, Static, a) == null) flags |= 4;
        if (t.GetMethod("visit", 2, hidden, a) != null && t.GetMethod("Visit", 2, a) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Numeric(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Open(owner).GetType("Catalog.Scalar")!;
        var types = new[] { typeof(int) };
        var wide = t.GetMethod("Pick", 1, types)!;
        int flags = t.GetMethod("Pick", 1, Exact, types) == null && wide != null ? 1 : 0;
        if (t.GetMethod("Pick", 0, Exact, types) != wide && t.GetMethod("Pick", 2, Exact, types) == null) flags |= 2;
        types[0] = typeof(long);
        if (t.GetMethod("pick", 1, Fold, types) == wide && t.GetMethod("Pick", 0, types) == null) flags |= 4;
        types[0] = typeof(object);
        if (t.GetMethod("Pick", 2, Exact, types) != null && t.GetMethod("Pick", 1, types) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Empty(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Open(owner).GetType("Catalog.Scalar")!;
        var args = new Type[0];
        var one = t.GetMethod("Empty", 1, args)!;
        var two = t.GetMethod("Empty", 2, Exact, args)!;
        int flags = one != two && one.MetadataToken != two.MetadataToken ? 1 : 0;
        if (t.GetMethod("empty", 1, Fold, args) == one && t.GetMethod("Empty", 0, args) != one) flags |= 2;
        if (t.GetMethod("Empty", 10, args) == null && t.GetMethod("Empty", 1, new[] { typeof(int) }) == null) flags |= 4;
        if (one.IsGenericMethod && two.IsGenericMethodDefinition && two.GetGenericArguments().Length == 2) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Guards(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Open(owner).GetType("Catalog.Scalar")!;
        var args = new[] { typeof(int) };
        int flags = 0;
        try { _ = t.GetMethod(null!, -1, args); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "name") flags |= 1; }
        try { _ = t.GetMethod("Pick", -1, Exact, null!); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "genericParameterCount" && ex.HResult == unchecked((int)0x80131502) &&
                (int)ex.ActualValue! == -1 && ex.Message == "genericParameterCount ('-1') must be a non-negative value. " +
                "(Parameter 'genericParameterCount')\r\nActual value was -1.") flags |= 2;
        }
        try { _ = t.GetMethod("Missing", int.MinValue, args); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "genericParameterCount" && (int)ex.ActualValue! == int.MinValue &&
                ex.Message == "genericParameterCount ('-2147483648') must be a non-negative value. " +
                "(Parameter 'genericParameterCount')\r\nActual value was -2147483648.") flags |= 4;
        }
        if (t.GetMethod("Pick", 0, args) != null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Retry(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Forms(Open(owner))[0];
        var args = t.GetGenericArguments();
        int flags = 0;
        try { _ = t.GetMethod("Read", 1, null!); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "types") flags |= 1; }
        args[1] = null!;
        try { _ = t.GetMethod("Missing", 0, Exact, args); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "types") flags |= 2; }
        args[1] = t.GetGenericArguments()[1];
        if (t.GetMethod("Read", 1, args) != null) flags |= 4;
        if (t.GetMethod("Read", 0, args) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Collision(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var image = Open(owner);
        var forms = Forms(image);
        var a = new[] { forms[0].GetGenericArguments()[0] };
        var scalar = image.GetType("Catalog.Scalar")!;
        int flags = 0;
        try { _ = forms[0].GetMethod("cross", 1, Fold, a); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.HResult == unchecked((int)0x8000211D) &&
                ex.Message == "Ambiguous match found for 'Catalog.Route`2[Catalog.A,Catalog.B] Int32 Cross[X](Catalog.A)'.")
                flags |= 1;
        }
        try { _ = forms[1].GetMethod("Read", 1, Exact, a); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Catalog.Route`2[Catalog.A,Catalog.A] Int32 Read[X](Catalog.A)'.")
                flags |= 2;
        }
        try { _ = scalar.GetMethod("echo", 1, Fold, new[] { typeof(int) }); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Catalog.Scalar X Echo[X](Int32)'.")
                flags |= 4;
        }
        if (forms[0].GetMethod("Cross", 1, Exact, a) != forms[0].GetMethod("CROSS", 1, Exact, a) &&
            forms[1].GetMethod("Read", 2, a) != null && forms[1].GetMethod("Read", 3, a) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Variable(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Open(owner).GetType("Catalog.Scalar")!;
        var a = new[] { typeof(int) };
        int flags = t.GetMethod("Test", 1, Exact, a) == null ? 1 : 0;
        if (t.GetMethod("Test", 1, a) == null) flags |= 2;
        if (t.GetMethod("Open", 1, Exact, a) == t.GetMethod("Open", 1, a)) flags |= 4;
        if (t.GetMethod("Open", 1, new[] { typeof(string) }) == null && t.GetMethod("Open", 1, a) != null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Ownership(int x)
    {
        var left = new AssemblyLoadContext("count", true);
        var right = new AssemblyLoadContext("count", true);
        var t = Open(left).GetType("Catalog.Scalar")!;
        var other = Open(right).GetType("Catalog.Scalar")!;
        var method = t.GetMethod("Test")!;
        var parameter = method.GetGenericArguments();
        var alias = t.GetMethod("Test", 1, Exact, parameter)!;
        var foreign = other.GetMethod("Test")!.GetGenericArguments();
        int flags = alias == method && alias.GetGenericArguments()[0] == parameter[0] ? 1 : 0;
        if (parameter[0].IsGenericMethodParameter && parameter[0].GenericParameterPosition == 0) flags |= 2;
        if (t.GetMethod("Test", 1, Exact, foreign) == null && parameter[0] != foreign[0]) flags |= 4;
        if (t.GetMethod("Test", 1, parameter) == method && other.GetMethod("Test", 1, foreign) != method) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    public static int Unspecified(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var image = Open(owner);
        var route = Forms(image)[0];
        var a = new[] { route.GetGenericArguments()[0] };
        var t = image.GetType("Catalog.Scalar")!;
        int flags = 0;
        try { _ = route.GetMethod("Read", Exact, a); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Catalog.Route`2[Catalog.A,Catalog.B] Int32 Read(Catalog.A)'.")
                flags |= 1;
        }
        try { _ = t.GetMethod("Empty", new Type[0]); }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message == "Ambiguous match found for 'Catalog.Scalar System.String Empty()'.") flags |= 2;
        }
        if (route.GetMethod("Read", 0, Exact, a) != route.GetMethod("Read", 1, Exact, a)) flags |= 4;
        if (!t.GetMethod("Empty", 0, new Type[0])!.IsGenericMethod) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Modifiers(int x)
    {
        var owner = new AssemblyLoadContext("count", true);
        var t = Forms(Open(owner))[0];
        var types = t.GetGenericArguments();
        var direct = t.GetMethod("Read", 1, types)!;
        int flags = t.GetMethod("Read", 1, types, null) == direct ? 1 : 0;
        if (t.GetMethod("read", 1, Fold, null, types, null) == direct) flags |= 2;
        // CoreLib's FilterApplyMethodBase checks (callConv & Any) == 0, so both
        // Standard and VarArgs admit the same method; verify match and arity miss.
        if (t.GetMethod("Read", 1, Exact, null, CallingConventions.Standard, types, null) == direct &&
            t.GetMethod("Read", 1, Exact, null, CallingConventions.VarArgs, types, null) == direct &&
            t.GetMethod("Read", 2, Exact, null, CallingConventions.Standard, types, null) == null) flags |= 4;
        try { _ = t.GetMethod("Read", -113, Exact, null, CallingConventions.Any, types, null); }
        catch (ArgumentOutOfRangeException ex)
        {
            if ((int)ex.ActualValue! == -113 && ex.Message == "genericParameterCount ('-113') must be a non-negative value. " +
                "(Parameter 'genericParameterCount')\r\nActual value was -113.") flags |= 8;
        }
        owner.Unload();
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[]
                 { Select, Order, Scope, Numeric, Empty, Guards, Retry, Collision, Variable,
                   Ownership, Unspecified, Modifiers })
        {
            Console.Write("Arity\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
