extern alias left;
extern alias right;
using System;
using System.Reflection;

public class LocalPayload { }

public class Derived<T> : left::Distant.Origin<T>
{
    public T Local;
    public new T Same => Local;
    public new int Mark => 17;
    public new LocalPayload Masked => null;
    public new left::Distant.Payload Mirror => null;
}

public sealed class Other<T> : right::Distant.Origin<T> { }
public sealed class Closed : left::Distant.Origin<int>
{
    public new string Mark => "hidden";
}

public class Descendant : Derived<string> { }
public class Through<X, Y> : right::Distant.Route<Y, X> { }
public class Flat : left::Distant.Plain { }

public static class MemberImports
{
    private const BindingFlags Visible = BindingFlags.Public | BindingFlags.Instance;
    private const BindingFlags Private = BindingFlags.NonPublic | BindingFlags.Instance;
    private const BindingFlags Own = Visible | BindingFlags.DeclaredOnly;
    private const BindingFlags Shared = BindingFlags.Public | BindingFlags.Static;
    private static int Mix(int n, int value) => unchecked(n * 31 + value);

    public static int Inherited(int seed)
    {
        var t = typeof(Derived<int>);
        var item = t.GetField("Item")!;
        var data = t.GetProperty("Data")!;
        int n = Mix(seed, item.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, data.PropertyType == item.FieldType ? 1 : 0);
        n = Mix(n, data.DeclaringType == item.DeclaringType ? 1 : 0);
        n = Mix(n, data.ReflectedType == t ? 1 : 0);
        return Mix(n, item.ReflectedType == t ? 1 : 0);
    }

    public static int Direct(int seed)
    {
        int n = Mix(seed, 1);
        var t = typeof(left::Distant.Origin<int>);
        var field = t.GetField("Item", Own)!;
        var data = t.GetProperty("Data", Own)!;
        n = Mix(n, field.DeclaringType == t ? 1 : 0);
        n = Mix(n, field.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, data.GetSetMethod(true)!.DeclaringType == t ? 1 : 0);
        return Mix(n, data.GetMethod!.ReflectedType == t ? 1 : 0);
    }

    public static int Identity(int seed)
    {
        var a = typeof(Derived<int>);
        var b = typeof(Other<int>);
        var f = a.GetField("Item")!;
        var g = b.GetField("Item")!;
        int n = Mix(seed, f.MetadataToken == g.MetadataToken ? 1 : 0);
        n = Mix(n, f.DeclaringType!.MetadataToken == g.DeclaringType!.MetadataToken ? 1 : 0);
        n = Mix(n, f.DeclaringType == g.DeclaringType ? 1 : 0);
        n = Mix(n, f.DeclaringType == typeof(left::Distant.Origin<int>) ? 1 : 0);
        n = Mix(n, g.DeclaringType == typeof(right::Distant.Origin<int>) ? 1 : 0);
        return Mix(n, f == g ? 1 : 0);
    }

    public static int Accessors(int seed)
    {
        var t = typeof(Other<string>);
        var data = t.GetProperty("data", Visible | BindingFlags.IgnoreCase)!;
        int n = Mix(seed, data.CanWrite ? 1 : 0);
        n = Mix(n, data.GetSetMethod(true) == null ? 1 : 0);
        n = Mix(n, data.GetMethod!.DeclaringType == data.DeclaringType ? 1 : 0);
        n = Mix(n, data.GetMethod!.ReflectedType == t ? 1 : 0);
        return Mix(n, data.GetMethod!.ReturnType == typeof(string) ? 1 : 0);
    }

    public static int Hidden(int seed)
    {
        int n = Mix(seed, 1);
        var t = typeof(Derived<string>);
        var field = t.GetField("Local")!;
        n = Mix(n, t.GetProperty("Same")!.DeclaringType == t ? 1 : 0);
        n = Mix(n, t.GetProperty("Mark")!.DeclaringType == t ? 1 : 0);
        n = Mix(n, t.GetProperty("Same")!.PropertyType == field.FieldType ? 1 : 0);
        n = Mix(n, t.GetField("Item", Own) == null ? 1 : 0);
        return Mix(n, t.GetProperties(Visible).Length);
    }

    public static int Ambiguous(int seed)
    {
        var t = typeof(Closed);
        try
        {
            t.GetProperty("Mark", Visible);
            return -1;
        }
        catch (AmbiguousMatchException)
        {
            var own = t.GetProperty("Mark", Own)!;
            int n = Mix(seed, own.PropertyType == typeof(string) ? 1 : 0);
            return Mix(n, t.GetProperties(Visible).Length);
        }
    }

    public static int Flags(int seed)
    {
        var t = typeof(Closed);
        var flags = Shared | BindingFlags.FlattenHierarchy;
        var field = t.GetField("Shared", flags)!;
        int n = Mix(seed, field.IsStatic ? 1 : 0);
        n = Mix(n, (int)field.Attributes);
        n = Mix(n, field.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, t.GetField("Shared", Shared) == null ? 1 : 0);
        n = Mix(n, t.GetProperty("Caption", Shared) == null ? 1 : 0);
        return Mix(n, t.GetProperty("Caption", flags)!.PropertyType == typeof(int) ? 1 : 0);
    }

    public static int Protection(int seed)
    {
        var t = typeof(Derived<bool>);
        int n = Mix(seed, t.GetField("Hidden", Private) == null ? 1 : 0);
        n = Mix(n, t.GetField("Protected", Private)!.IsFamily ? 1 : 0);
        n = Mix(n, t.GetField("Protected", Private)!.FieldType == typeof(bool) ? 1 : 0);
        return Mix(n, t.GetField("Protected", Visible) == null ? 1 : 0);
    }

    public static int Order(int seed)
    {
        var t = typeof(Through<string, int>);
        var k = t.GetField("Key")!;
        var v = t.GetProperty("Extra")!;
        var item = t.GetField("Item")!;
        int n = Mix(seed, k.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, item.FieldType == typeof(string) ? 1 : 0);
        n = Mix(n, v.PropertyType == typeof(string) ? 1 : 0);
        n = Mix(n, v.DeclaringType == typeof(right::Distant.Route<int, string>) ? 1 : 0);
        return Mix(n, item.DeclaringType == typeof(right::Distant.Origin<string>) ? 1 : 0);
    }

    public static int Chain(int seed)
    {
        var t = typeof(Descendant);
        var field = t.GetField("Item")!;
        int n = Mix(seed, t.BaseType == typeof(Derived<string>) ? 1 : 0);
        n = Mix(n, t.BaseType!.BaseType == field.DeclaringType ? 1 : 0);
        n = Mix(n, field.DeclaringType!.BaseType == typeof(object) ? 1 : 0);
        return Mix(n, field.ReflectedType == t ? 1 : 0);
    }

    public static int PlainParent(int seed)
    {
        var t = typeof(Flat);
        var field = t.GetField("Number")!;
        var label = t.GetProperty("Label")!;
        int n = Mix(seed, field.DeclaringType == typeof(left::Distant.Plain) ? 1 : 0);
        n = Mix(n, t.BaseType == label.DeclaringType ? 1 : 0);
        n = Mix(n, label.PropertyType == typeof(string) ? 1 : 0);
        return Mix(n, label.ReflectedType == t ? 1 : 0);
    }

    public static int Names(int seed)
    {
        var t = typeof(Derived<int>).GetProperty("Data")!.DeclaringType!;
        int n = Mix(seed, t.Name.Length);
        n = Mix(n, t.Namespace!.Length);
        n = Mix(n, t.IsConstructedGenericType ? 1 : 0);
        n = Mix(n, t.ContainsGenericParameters ? 1 : 0);
        return Mix(n, t.GetProperty("Data", Own)!.Name.Length);
    }

    public static int Modules(int seed)
    {
        var l = typeof(Derived<int>).GetProperty("Data")!;
        var r = typeof(Other<int>).GetProperty("Data")!;
        int n = Mix(seed, l.MetadataToken == r.MetadataToken ? 1 : 0);
        n = Mix(n, l.Module == r.Module ? 1 : 0);
        n = Mix(n, l.Module == l.DeclaringType!.Module ? 1 : 0);
        n = Mix(n, l.Module == typeof(MemberImports).Module ? 1 : 0);
        return Mix(n, r.Module == r.GetMethod!.Module ? 1 : 0);
    }

    public static int Enumerate(int seed)
    {
        var t = typeof(Derived<int>);
        int n = seed;
        foreach (var f in t.GetFields(Visible))
        {
            n = Mix(n, f.DeclaringType == t ? 1 : 0);
            n = Mix(n, f.ReflectedType == t ? 1 : 0);
            n = Mix(n, f.FieldType == typeof(int) ? 1 : 0);
        }
        foreach (var p in t.GetProperties(Visible))
        {
            n = Mix(n, p.DeclaringType == t ? 1 : 0);
            n = Mix(n, p.GetMethod!.DeclaringType == p.DeclaringType ? 1 : 0);
            n = Mix(n, p.ReflectedType == t ? 1 : 0);
        }
        return n;
    }

    public static int ClosedIdentity(int seed)
    {
        var a = typeof(Derived<int>).GetProperty("Data")!;
        var b = typeof(Derived<bool>).GetProperty("Data")!;
        var direct = typeof(left::Distant.Origin<int>).GetProperty("Data")!;
        int n = Mix(seed, a.MetadataToken == b.MetadataToken ? 1 : 0);
        n = Mix(n, a.DeclaringType == b.DeclaringType ? 1 : 0);
        n = Mix(n, a.DeclaringType == direct.DeclaringType ? 1 : 0);
        n = Mix(n, a == direct ? 1 : 0);
        return Mix(n, a == typeof(Derived<int>).GetProperty("Data") ? 1 : 0);
    }

    public static int SeparateNames(int seed)
    {
        var t = typeof(Derived<int>);
        try
        {
            t.GetProperty("Masked");
            return -2;
        }
        catch (AmbiguousMatchException)
        {
            var own = t.GetProperty("Masked", Own)!;
            var parent = t.BaseType!.GetProperty("Masked", Own)!;
            int n = Mix(seed, own.PropertyType == typeof(LocalPayload) ? 1 : 0);
            n = Mix(n, parent.PropertyType == typeof(left::Distant.Payload) ? 1 : 0);
            n = Mix(n, own.PropertyType != parent.PropertyType ? 1 : 0);
            return Mix(n, own.PropertyType.MetadataToken == parent.PropertyType.MetadataToken ? 1 : 0);
        }
    }

    public static int SameName(int seed)
    {
        var t = typeof(Derived<int>);
        var prop = t.GetProperty("Mirror")!;
        var inherited = t.BaseType!.GetProperty("Mirror")!;
        int n = Mix(seed, prop.DeclaringType == t ? 1 : 0);
        n = Mix(n, prop.PropertyType == inherited.PropertyType ? 1 : 0);
        n = Mix(n, prop.PropertyType == typeof(left::Distant.Payload) ? 1 : 0);
        return Mix(n, prop.GetMethod!.ReturnType == inherited.GetMethod!.ReturnType ? 1 : 0);
    }

    public static int NamedFields(int seed)
    {
        var f = typeof(Derived<string>).GetField("Body")!;
        var g = typeof(Other<string>).GetField("Body")!;
        int n = Mix(seed, f.FieldType == typeof(left::Distant.Payload) ? 1 : 0);
        n = Mix(n, g.FieldType == typeof(right::Distant.Payload) ? 1 : 0);
        n = Mix(n, f.FieldType == g.FieldType ? 1 : 0);
        return Mix(n, f.FieldType.Module == f.Module ? 1 : 0);
    }

    public static int Definitions(int seed)
    {
        var first = typeof(Derived<int>).GetProperty("Data")!;
        var second = typeof(Derived<bool>).GetProperty("Data")!;
        var other = typeof(Other<int>).GetProperty("Data")!;
        int n = Mix(seed, first.HasSameMetadataDefinitionAs(second) ? 1 : 0);
        n = Mix(n, first.HasSameMetadataDefinitionAs(other) ? 1 : 0);
        n = Mix(n, first.GetMethod!.HasSameMetadataDefinitionAs(second.GetMethod!) ? 1 : 0);
        n = Mix(n, first.DeclaringType!.HasSameMetadataDefinitionAs(second.DeclaringType!) ? 1 : 0);
        n = Mix(n, first.DeclaringType!.HasSameMetadataDefinitionAs(other.DeclaringType!) ? 1 : 0);
        return Mix(n, typeof(Derived<int>).HasSameMetadataDefinitionAs(typeof(Derived<bool>)) ? 1 : 0);
    }

    public static int Views(int seed)
    {
        var first = typeof(Derived<int>).GetProperty("Data")!;
        var second = typeof(Derived<bool>).GetProperty("Data")!;
        var direct = typeof(left::Distant.Origin<int>).GetProperty("Data")!;
        int n = Mix(seed, (MemberInfo)first == second ? 1 : 0);
        n = Mix(n, (MemberInfo)first != direct ? 1 : 0);
        n = Mix(n, (MemberInfo)first == typeof(Derived<int>).GetProperty("Data")! ? 1 : 0);
        n = Mix(n, (MemberInfo)first.GetMethod! == direct.GetMethod! ? 1 : 0);
        n = Mix(n, first.GetMethod!.IsStatic ? 1 : 0);
        return Mix(n, first.GetMethod!.IsPublic ? 1 : 0);
    }

    public static int Healthy(int seed)
    {
        int n = Mix(seed, typeof(MemberImports).Name.Length);
        return Mix(n, typeof(MemberImports).BaseType == typeof(object) ? 1 : 0);
    }
}
