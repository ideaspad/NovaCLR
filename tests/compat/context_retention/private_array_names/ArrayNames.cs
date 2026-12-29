using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class ArrayNames
{
    private const string First = "Crate, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Later = "Crate, Version=3.1.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Packet = "Freight.Outer+Packet";

    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int Nested(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        var packet = image.GetType(Packet, true)!;
        var label = packet.GetNestedType("Label")!;
        int flags = label == packet.GetNestedType("Freight.Label") && label.DeclaringType == packet &&
            label.IsNestedPublic && !label.IsPublic && label.IsVisible ? 1 : 0;
        if (packet.GetNestedType("Freight.Detail", BindingFlags.NonPublic) == image.GetType(Packet + "+Detail") &&
            packet.GetNestedType("Detail") == null) flags |= 2;
        if (packet.GetNestedType("Other.Label") == null && packet.GetNestedType("Label[]") == null &&
            packet.GetNestedType("Packet+Label") == null) flags |= 4;
        if (packet.GetNestedType("Freight.LABEL", BindingFlags.Public | BindingFlags.IgnoreCase) == label &&
            packet.GetNestedType("FREIGHT.LABEL", BindingFlags.Public | BindingFlags.IgnoreCase) == null &&
            packet.GetNestedType("Freight.LABEL") == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Ambiguous(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        var outer = image.GetType("Freight.Outer")!;
        var first = outer.GetNestedType("Freight.Route");
        var second = outer.GetNestedType("Freight.ROUTE");
        int flags = first != null && second != null && first != second ? 1 : 0;
        try { _ = outer.GetNestedType("Freight.route", BindingFlags.Public | BindingFlags.IgnoreCase); }
        catch (AmbiguousMatchException) { flags |= 2; }
        if (image.GetType("Freight.Outer+ROUTE[]", true, true)!.GetElementType() == first) flags |= 4;
        if (image.GetType("Freight.Outer+ROUTE[]")!.GetElementType() == second) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Vector(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        var element = image.GetType(Packet, true)!;
        var array = image.GetType(Packet + "[]", true)!;
        int flags = array == element.MakeArrayType() && array.GetElementType() == element ? 1 : 0;
        if (array.IsArray && array.HasElementType && array.IsSZArray && !array.IsVariableBoundArray &&
            array.GetArrayRank() == 1) flags |= 2;
        if (array.Name == "Packet[]" && array.Namespace == "Freight" && array.FullName == Packet + "[]") flags |= 4;
        if (array.Assembly == image && array.Module == element.Module &&
            array.AssemblyQualifiedName == Packet + "[], " + First) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Matrix(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Right.dll");
        var vector = image.GetType(Packet + "[]", true)!;
        var single = image.GetType(Packet + "[*]", true)!;
        var matrix = image.ManifestModule.GetType(Packet + "[,,]", true, false)!;
        int flags = single != vector && single.GetArrayRank() == 1 && !single.IsSZArray ? 1 : 0;
        if (single.IsVariableBoundArray && single.GetElementType() == vector.GetElementType()) flags |= 2;
        if (matrix.GetArrayRank() == 3 && matrix.GetElementType() == single.GetElementType() &&
            matrix.IsArray && !matrix.IsSZArray && matrix.IsVariableBoundArray) flags |= 4;
        if (matrix == image.GetType(Packet + "[ , , ]") && single == image.GetType(Packet + "[ * ]") &&
            matrix.FullName == Packet + "[,,]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Jagged(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        var element = image.GetType(Packet + "+Label", true)!;
        var a = image.GetType(Packet + "+Label[,][]", true)!;
        var b = image.GetType(Packet + "+Label[][,]", true)!;
        int flags = a != b && a.GetArrayRank() == 1 && b.GetArrayRank() == 2 ? 1 : 0;
        if (a.GetElementType()!.GetArrayRank() == 2 && b.GetElementType()!.IsSZArray &&
            b.GetElementType() == element.MakeArrayType()) flags |= 2;
        if (a.GetElementType()!.GetElementType() == element && b.GetElementType()!.GetElementType() == element &&
            a == a.GetElementType()!.MakeArrayType()) flags |= 4;
        if (a.Name == "Label[,][]" && a.AssemblyQualifiedName == Packet + "+Label[,][], " + First &&
            b.FullName == Packet + "+Label[][,]") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Lookup(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Right.dll");
        var array = image.GetType("freight.outer+packet+label[]", true, true)!;
        int flags = array == image.ManifestModule.GetType("FREIGHT.OUTER+PACKET+LABEL[ ]", true) ? 1 : 0;
        if (array.GetElementType() == image.GetType(Packet)!.GetNestedType("Label")) flags |= 2;
        if (array.Name == "Label[]" && array.GetNestedType("Label") == null && array.DeclaringType == null &&
            array.ReflectedType == null && !array.IsNested) flags |= 4;
        if (array.IsCollectible && array.IsPublic && array.IsVisible && !array.IsTypeDefinition &&
            array.MetadataToken == 0x02000000) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Visibility(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        var packet = image.GetType(Packet)!;
        var hidden = packet.GetNestedType("Detail", BindingFlags.NonPublic)!;
        var array = hidden.MakeArrayType();
        int flags = array == image.GetType(Packet + "+Detail[]") && array.GetElementType() == hidden ? 1 : 0;
        if (!array.IsVisible && array.IsPublic && !array.IsNested && array.DeclaringType == null) flags |= 2;
        if (!hidden.IsArray && !hidden.HasElementType && hidden.GetElementType() == null && hidden.IsTypeDefinition &&
            hidden.IsNestedPrivate && !hidden.IsVisible)
            flags |= 4;
        try { _ = hidden.GetArrayRank(); }
        catch (ArgumentException) { flags |= 8; }
        owner.Unload();
        return x ^ flags;
    }

    public static int Missing(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        int flags = image.GetType(Packet + "+Absent[,]") == null ? 1 : 0;
        try { _ = image.GetType(Packet + "+Absent[]", true); }
        catch (TypeLoadException) { flags |= 2; }
        try { _ = image.GetType(Packet + "[*,*]", true); }
        catch (ArgumentException) { flags |= 4; }
        if (image.GetType(Packet + "[") == null && image.GetType(Packet + "[]]") == null &&
            image.GetType(Packet + "[]")!.GetElementType() == image.GetType(Packet)) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Limits(int x)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var image = Read(owner, "Left.dll");
        int flags = 0;
        try { _ = image.GetType("Freight.Outer+Window[]"); }
        catch (TypeLoadException) { flags |= 1; }
        try { _ = image.GetType("Freight.Outer+Window")!.MakeArrayType(); }
        catch (TypeLoadException) { flags |= 2; }
        try { _ = image.GetType(Packet + "[,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,]"); }
        catch (TypeLoadException) { flags |= 4; }
        if (image.GetType(Packet + "[,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,]", true)!.GetArrayRank() == 32)
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Parallel(int x)
    {
        var left = new AssemblyLoadContext("crate", true);
        var right = new AssemblyLoadContext("crate", true);
        var a = Read(left, "Left.dll");
        var b = Read(right, x < 0 ? "Left.dll" : "Right.dll");
        var t = a.GetType(Packet + "[][]", true)!;
        var u = b.GetType(Packet + "[][]", true)!;
        int flags = t != u && t.GetElementType() != u.GetElementType() ? 1 : 0;
        if (t.Assembly == a && u.Assembly == b && t.Module != u.Module) flags |= 2;
        if (t == a.GetType(Packet + "[]")!.MakeArrayType() && u == b.ManifestModule.GetType(Packet + "[][]"))
            flags |= 4;
        if (t.GetElementType()!.GetElementType()!.Module == a.ManifestModule &&
            u.GetElementType()!.GetElementType()!.Module == b.ManifestModule &&
            u.Assembly.FullName == (x < 0 ? First : Later)) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int n = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == First || image.FullName == Later) ++n;
        return n;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; i++)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Count();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type Keep(string file)
    {
        var owner = new AssemblyLoadContext("crate", true);
        var array = Read(owner, file).GetType(Packet + "+Label[][,]", true)!;
        owner.Unload();
        return array;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Check(int before)
    {
        var a = Keep("Left.dll");
        int flags = Drain() == before + 1 ? 1 : 0;
        var b = Keep("Right.dll");
        if (Drain() == before + 2 && a != b && a.GetElementType() != b.GetElementType()) flags |= 2;
        if (a.GetElementType()!.GetElementType()!.Assembly.FullName == First &&
            b.GetElementType()!.GetElementType()!.Assembly.FullName == Later &&
            a.Module.GetType(Packet + "+Label[][,]") == a) flags |= 4;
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
    private static int Prepare(Type[] types)
    {
        types[0] = Keep("Left.dll");
        types[1] = Keep("Right.dll");
        return types.Length == 2 && types[0] != types[1] && types[0].Name == "Label[][,]" &&
            types[0].Namespace == "Freight" ? 2 : 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Probe(Type[] types, int before)
    {
        // Do not leave a copy of the first element on a live JIT frame
        // when testing collection after removing just that array slot.
        int flags = Prepare(types);
        if (Drain() == before + 2) flags |= 1;
        types[0] = null!;
        if (Drain() == before + 1 && types[0] == null &&
            types[1].GetElementType()!.GetElementType()!.Assembly.FullName == Later) flags |= 4;
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Enter(int before)
    {
        return Probe(new Type[2], before);
    }

    public static int Arguments(int x)
    {
        int before = Drain();
        int flags = Enter(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Inspect(Type[] types)
    {
        int flags = types.Length == 1 && types[0] == null ? 1 : 0;
        try { types[types.Length] = null!; }
        catch (IndexOutOfRangeException) { flags |= 2; }
        try { _ = types[-types.Length]; }
        catch (IndexOutOfRangeException) { flags |= 4; }
        return flags;
    }

    public static int Bounds(int x)
    {
        int flags = Inspect(new Type[1]);
        int negative = x == 0 ? -1 : -2;
        try { _ = new Type[negative]; }
        catch (OverflowException) { flags |= 8; }
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[]
                 { Nested, Ambiguous, Vector, Matrix, Jagged, Lookup, Visibility, Missing, Limits, Parallel,
                   Lifetime, Arguments, Bounds })
        {
            Console.Write("ArrayNames\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
