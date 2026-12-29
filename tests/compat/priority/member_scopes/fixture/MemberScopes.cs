#pragma warning disable CS0169, CS0649
using System;
using System.Reflection;

public class Origin<T>
{
    public T Item;
    public T Data { get; private set; }
    protected T Marker;
    private T Hidden;
    public static T Shared;
    public static T Caption { get; set; }
    public T Same => Item;
    public T Mixed => Item;
}

public class Route<U> : Origin<U>
{
    public U Extra;
    public U Next { get; protected set; }
}

public class Leaf : Route<int>
{
    public new int Same => 1;
    public new string Mixed => "text";
}

public sealed class Descendant : Leaf { }

public sealed class Pair<T, U>
{
    public T Key;
    public U Value { get; private set; }
}

public sealed class Box<T>
{
    public T Item;
    public T Value { get; set; }
}

public sealed class Reordered<T, U> : Route<U>
{
    public T First;
}

public sealed class VectorRoute<T> : Origin<T[]>
{
    public T[] Buffer;
    public T[] Elements => Buffer;
}

public sealed class FixedVector : Origin<int[]> { }

public class Token
{
    public int Input;
    public int Number => Input;
}

public static class MemberScopes
{
    private const BindingFlags Visible = BindingFlags.Public | BindingFlags.Instance;
    private const BindingFlags Other = BindingFlags.NonPublic | BindingFlags.Instance;
    private const BindingFlags Own = Visible | BindingFlags.DeclaredOnly;
    private const BindingFlags Shared = BindingFlags.Public | BindingFlags.Static;
    private static int Mix(int seed, int step) => unchecked(seed * 31 + step);

    public static int Local(int seed)
    {
        var field = typeof(Box<int>).GetField("Item", Own)!;
        var prop = typeof(Box<string>).GetProperty("Value", Own)!;
        int n = Mix(seed, field.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, field.DeclaringType == typeof(Box<int>) ? 1 : 0);
        n = Mix(n, prop.PropertyType == typeof(string) ? 1 : 0);
        return Mix(n, prop.ReflectedType == typeof(Box<string>) ? 1 : 0);
    }

    public static int Multi(int seed)
    {
        Type source = typeof(Pair<string, int>);
        var key = source.GetField("Key", Own)!;
        var value = source.GetProperty("Value", Own)!;
        int n = Mix(seed, key.FieldType == typeof(string) ? 1 : 0);
        n = Mix(n, value.PropertyType == typeof(int) ? 1 : 0);
        n = Mix(n, value.DeclaringType == source ? 1 : 0);
        n = Mix(n, value.GetSetMethod(true)!.DeclaringType == source ? 1 : 0);
        return Mix(n, value.GetSetMethod(false) == null ? 1 : 0);
    }

    public static int InheritedField(int seed)
    {
        Type source = typeof(Leaf);
        var item = source.GetField("Item", Visible)!;
        int n = Mix(seed, item.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, item.DeclaringType == typeof(Origin<int>) ? 1 : 0);
        n = Mix(n, item.ReflectedType == source ? 1 : 0);
        n = Mix(n, source.GetField("Item", Own) == null ? 1 : 0);
        n = Mix(n, source.GetField("Hidden", Other) == null ? 1 : 0);
        return Mix(n, source.GetField("Marker", Other)!.IsFamily ? 1 : 0);
    }

    public static int InheritedProperty(int seed)
    {
        Type source = typeof(Route<string>);
        var prop = source.GetProperty("data", Visible | BindingFlags.IgnoreCase)!;
        int n = Mix(seed, prop.DeclaringType == typeof(Origin<string>) ? 1 : 0);
        n = Mix(n, prop.PropertyType == typeof(string) ? 1 : 0);
        n = Mix(n, prop.GetMethod!.ReturnType == typeof(string) ? 1 : 0);
        n = Mix(n, prop.GetMethod!.ReflectedType == source ? 1 : 0);
        n = Mix(n, prop.CanWrite ? 1 : 0);
        return Mix(n, prop.GetSetMethod(true) == null ? 1 : 0);
    }

    public static int StaticMembers(int seed)
    {
        var source = typeof(Leaf);
        var flags = Shared | BindingFlags.FlattenHierarchy;
        int n = Mix(seed, source.GetField("Shared", Shared) == null ? 1 : 0);
        n = Mix(n, source.GetProperty("Caption", Shared) == null ? 1 : 0);
        n = Mix(n, source.GetField("Shared", flags)!.FieldType == typeof(int) ? 1 : 0);
        return Mix(n, source.GetProperty("Caption", flags)!.PropertyType == typeof(int) ? 1 : 0);
    }

    public static int Unique(int seed)
    {
        var source = typeof(Leaf);
        int n = seed;
        // The two original property signatures still differ (!0 vs Int32)
        // even though both PropertyType results are now System.Int32.
        try
        {
            source.GetProperty("Same", Visible);
            return -2;
        }
        catch (AmbiguousMatchException)
        {
            n = Mix(n, source.GetProperty("Same", Own)!.DeclaringType == source ? 1 : 0);
        }
        try
        {
            source.GetProperty("Mixed", Visible);
            return -1;
        }
        catch (AmbiguousMatchException)
        {
            n = Mix(n, source.GetProperty("Mixed", Own)!.PropertyType == typeof(string) ? 1 : 0);
            return Mix(n, source.GetProperties(Visible).Length);
        }
    }

    public static int Members(int seed)
    {
        var t = typeof(Route<int>);
        var fields = t.GetFields(Visible);
        var properties = t.GetProperties(Visible);
        int n = Mix(seed, fields.Length);
        n = Mix(n, properties.Length);
        foreach (var f in fields)
        {
            n = Mix(n, f.FieldType == typeof(int) ? 1 : 0);
            n = Mix(n, f.DeclaringType == typeof(Origin<int>) ? 1 : 0);
            n = Mix(n, f.ReflectedType == t ? 1 : 0);
        }
        foreach (var p in properties)
        {
            n = Mix(n, p.PropertyType == typeof(int) ? 1 : 0);
            n = Mix(n, p.GetMethod!.DeclaringType == p.DeclaringType ? 1 : 0);
        }
        return n;
    }

    public static int Identities(int seed)
    {
        var first = typeof(Route<int>).GetField("Item", Visible)!;
        var second = typeof(Origin<int>).GetField("Item", Visible)!;
        var other = typeof(Route<string>).GetField("Item", Visible)!;
        int n = Mix(seed, first.MetadataToken == other.MetadataToken ? 1 : 0);
        n = Mix(n, first == second ? 1 : 0);
        n = Mix(n, first == other ? 1 : 0);
        n = Mix(n, first == typeof(Route<int>).GetField("Item", Visible) ? 1 : 0);
        return Mix(n, first.DeclaringType == other.DeclaringType ? 1 : 0);
    }

    public static int Simple(int seed)
    {
        var f = typeof(Leaf).GetField("Item")!;
        var p = typeof(Leaf).GetProperty("Data")!;
        int n = Mix(seed, f.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, p.PropertyType == typeof(int) ? 1 : 0);
        return Mix(n, f.DeclaringType == p.DeclaringType ? 1 : 0);
    }

    public static int Control(int seed)
    {
        var p = typeof(Leaf).GetProperty("Same", Own)!;
        return Mix(seed, p.PropertyType == typeof(int) && p.DeclaringType == typeof(Leaf) ? 1 : 0);
    }

    public static int ParentChain(int seed)
    {
        var t = typeof(Leaf);
        int n = Mix(seed, t.BaseType == typeof(Route<int>) ? 1 : 0);
        n = Mix(n, t.BaseType!.BaseType == typeof(Origin<int>) ? 1 : 0);
        var inherited = t.GetField("Item")!;
        n = Mix(n, inherited.DeclaringType == t.BaseType.BaseType ? 1 : 0);
        return Mix(n, inherited.DeclaringType!.BaseType == typeof(object) ? 1 : 0);
    }

    public static int Rebound(int seed)
    {
        var a = typeof(Reordered<int, string>);
        var b = typeof(Reordered<string, int>);
        int n = Mix(seed, a.GetField("First", Own)!.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, a.GetField("Item")!.FieldType == typeof(string) ? 1 : 0);
        n = Mix(n, b.GetField("Item")!.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, a.GetProperty("Data")!.DeclaringType == typeof(Origin<string>) ? 1 : 0);
        n = Mix(n, b.GetProperty("Data")!.DeclaringType == typeof(Origin<int>) ? 1 : 0);
        return Mix(n, a.GetField("Item")!.DeclaringType != b.GetField("Item")!.DeclaringType ? 1 : 0);
    }

    public static int SameWidth(int seed)
    {
        var a = typeof(Route<bool>).GetField("Item")!;
        var b = typeof(Route<int>).GetField("Item")!;
        int n = Mix(seed, a.FieldType == typeof(bool) ? 1 : 0);
        n = Mix(n, a.FieldType != b.FieldType ? 1 : 0);
        n = Mix(n, a.DeclaringType != b.DeclaringType ? 1 : 0);
        return Mix(n, a.MetadataToken == b.MetadataToken ? 1 : 0);
    }

    public static int NamedArgument(int seed)
    {
        var source = typeof(Route<Token>);
        var prop = source.GetProperty("Data")!;
        int n = Mix(seed, prop.PropertyType == typeof(Token) ? 1 : 0);
        n = Mix(n, prop.DeclaringType == typeof(Origin<Token>) ? 1 : 0);
        return Mix(n, source.GetField("Item")!.FieldType == typeof(Token) ? 1 : 0);
    }

    public static int Details(int seed)
    {
        var source = typeof(Route<int>);
        var shared = source.GetField("Shared", Shared | BindingFlags.FlattenHierarchy)!;
        var field = source.GetField("Item")!;
        int n = Mix(seed, shared.IsStatic ? 1 : 0);
        n = Mix(n, field.IsStatic ? 1 : 0);
        n = Mix(n, field.IsInitOnly ? 1 : 0);
        n = Mix(n, (int)shared.Attributes);
        n = Mix(n, shared.DeclaringType == typeof(Origin<int>) ? 1 : 0);
        return Mix(n, shared.ReflectedType == source ? 1 : 0);
    }

    public static int Indirect(int seed)
    {
        var source = typeof(Descendant);
        var field = source.GetField("Item")!;
        var property = source.GetProperty("Next")!;
        int n = Mix(seed, field.ReflectedType == source ? 1 : 0);
        n = Mix(n, property.ReflectedType == source ? 1 : 0);
        n = Mix(n, field.DeclaringType == typeof(Origin<int>) ? 1 : 0);
        n = Mix(n, property.GetMethod!.DeclaringType == typeof(Route<int>) ? 1 : 0);
        return Mix(n, property.GetSetMethod(true)!.ReflectedType == source ? 1 : 0);
    }

    public static int VectorArgument(int seed)
    {
        var a = typeof(Route<int[]>);
        var b = typeof(Route<string[]>);
        var field = a.GetField("Item")!;
        var property = b.GetProperty("Data")!;
        int n = Mix(seed, field.FieldType == typeof(int[]) ? 1 : 0);
        n = Mix(n, property.PropertyType == typeof(string[]) ? 1 : 0);
        n = Mix(n, field.DeclaringType == typeof(Origin<int[]>) ? 1 : 0);
        return Mix(n, property.DeclaringType != field.DeclaringType ? 1 : 0);
    }

    public static int DeclaringMetadata(int seed)
    {
        var source = typeof(Route<int>);
        var parent = source.GetProperty("Data")!.DeclaringType!;
        int n = Mix(seed, parent.Name.Length);
        n = Mix(n, parent.IsConstructedGenericType ? 1 : 0);
        n = Mix(n, parent.ContainsGenericParameters ? 1 : 0);
        n = Mix(n, parent.MetadataToken == typeof(Origin<bool>).MetadataToken ? 1 : 0);
        return Mix(n, parent.GetProperty("Data", Own)!.CanWrite ? 1 : 0);
    }

    public static int VectorMember(int seed)
    {
        var source = typeof(VectorRoute<int>);
        var field = source.GetField("Buffer", Own)!;
        var prop = source.GetProperty("Elements", Own)!;
        int n = Mix(seed, field.FieldType == typeof(int[]) ? 1 : 0);
        n = Mix(n, prop.PropertyType == field.FieldType ? 1 : 0);
        n = Mix(n, prop.GetMethod!.ReturnType == typeof(int[]) ? 1 : 0);
        return Mix(n, typeof(VectorRoute<string>).GetField("Buffer")!.FieldType == typeof(string[]) ? 1 : 0);
    }

    public static int VectorParent(int seed)
    {
        var first = typeof(VectorRoute<string>).GetField("Item")!;
        var second = typeof(FixedVector).GetProperty("Data")!;
        int n = Mix(seed, first.FieldType == typeof(string[]) ? 1 : 0);
        n = Mix(n, first.DeclaringType == typeof(Origin<string[]>) ? 1 : 0);
        n = Mix(n, second.PropertyType == typeof(int[]) ? 1 : 0);
        n = Mix(n, second.DeclaringType == typeof(VectorRoute<int>).BaseType ? 1 : 0);
        return Mix(n, first.DeclaringType != second.DeclaringType ? 1 : 0);
    }

    public static int Healthy(int seed)
    {
        var field = typeof(Token).GetField("Input", Visible)!;
        var property = typeof(Token).GetProperty("Number", Visible)!;
        int n = Mix(seed, field.FieldType == typeof(int) ? 1 : 0);
        return Mix(n, property.PropertyType == field.FieldType ? 1 : 0);
    }
}
