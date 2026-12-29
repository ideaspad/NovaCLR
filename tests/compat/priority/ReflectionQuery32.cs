#pragma warning disable CS0169, CS0649, CS0414, SYSLIB0050
using System;
using System.Reflection;
using R = System.Reflection.RuntimeReflectionExtensions;
using T = System.Reflection.TypeExtensions;

namespace QueryFixtures
{
    public interface IMarker { int Run(); }
    public interface ISecond { void Step(); }
    public delegate void Changed(int value);
    public class Base
    {
        public int Origin;
        public static int Shared;
        protected int Flag;
        private int Storage;
        public int Inherited { get; private set; }
        public void FromBase() { }
    }

    public class Example : Base, IMarker, ISecond
    {
        public sealed class PublicNode { }
        private sealed class HiddenNode { }
        public string? Title;
        [NonSerialized] public int Count;
        private int secret;
        protected string? code;
        private protected int A;
        protected internal int B;
        internal int C;
        private static int S;
        public static readonly int Size;
        public static int Amount;
        public int Score { get; private set; }
        public string? Text { get; set; }
        private int Answer => 42;
        public event Changed Tick { add { } remove { } }
        private static event Changed Closed { add { } remove { } }
        static Example() { Size = 8; }
        public Example() { }
        private Example(int value) { Count = value; }
        public int Run() => Count;
        public void Step() { }
        private static int Calculate() => 7;
        public static string? Describe() => null;
        public bool Read() => false;
    }

    public class Parent
    {
        public virtual int Visit(int value) => value;
        public int Separate() => 1;
    }

    public class Child : Parent
    {
        public override int Visit(int value) => value + 1;
        public new int Separate() => 2;
    }

    public class Overloads
    {
        public int Tag;
        public int TAG;
        public int Map() => 1;
        public int Map(int value) => value;
    }

    public class Plain
    {
        public int First;
        public int Second;
        public int Square(int x) => x * x;
    }
}

public static class ReflectionQuery32Cases
{
    private const BindingFlags All = BindingFlags.Public | BindingFlags.NonPublic |
        BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly;
    private const BindingFlags Private = BindingFlags.NonPublic | BindingFlags.Instance;
    private static int Mix(int x, int y) => unchecked((x * 31) ^ y);

    public static int Fields(int x)
    {
        var t = typeof(QueryFixtures.Example);
        var f = t.GetField("SeCrEt", Private | BindingFlags.IgnoreCase)!;
        int n = Mix(x, f.Name.Length);
        n = Mix(n, f.IsPrivate ? 1 : 0);
        n = Mix(n, f.IsPublic ? 1 : 0);
        n = Mix(n, f.IsAssembly ? 1 : 0);
        n = Mix(n, f.IsFamily ? 1 : 0);
        n = Mix(n, (int)f.Attributes);
        n = Mix(n, f.FieldType == typeof(int) ? 1 : 0);
        n = Mix(n, (int)f.MemberType);
        n = Mix(n, t.GetField("secret") == null ? 1 : 0);
        n = Mix(n, t.GetField("secret", Private) == f ? 1 : 0);
        n = Mix(n, t.GetField("Count") != f ? 1 : 0);
        return n;
    }

    public static int Visibility(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetField("A", Private)!.IsFamilyAndAssembly ? 1 : 0);
        n = Mix(n, t.GetField("B", Private)!.IsFamilyOrAssembly ? 1 : 0);
        n = Mix(n, t.GetField("C", Private)!.IsAssembly ? 1 : 0);
        n = Mix(n, t.GetField("code", Private)!.IsFamily ? 1 : 0);
        var count = t.GetField("Count")!;
        n = Mix(n, count.IsSpecialName ? 1 : 0);
        n = Mix(n, count.IsNotSerialized ? 1 : 0);
        n = Mix(n, count.IsPinvokeImpl ? 1 : 0);
        n = Mix(n, count.IsSecurityCritical ? 1 : 0);
        n = Mix(n, count.IsSecuritySafeCritical ? 1 : 0);
        return Mix(n, count.IsSecurityTransparent ? 1 : 0);
    }

    public static int BaseFields(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        var f = t.GetField("Origin", BindingFlags.Public | BindingFlags.Instance)!;
        int n = Mix(x, f.DeclaringType == typeof(QueryFixtures.Base) ? 1 : 0);
        n = Mix(n, f.ReflectedType == t ? 1 : 0);
        n = Mix(n, t.GetField("Flag", Private)!.IsFamily ? 1 : 0);
        n = Mix(n, t.GetField("Storage", Private) == null ? 1 : 0);
        n = Mix(n, t.GetField("Shared", BindingFlags.Static | BindingFlags.Public) == null ? 1 : 0);
        n = Mix(n, t.GetField("Shared", BindingFlags.Static | BindingFlags.Public | BindingFlags.FlattenHierarchy) != null ? 1 : 0);
        return Mix(n, t.GetField("Origin", All) == null ? 1 : 0);
    }

    public static int FieldLists(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetFields().Length);
        foreach (var f in t.GetFields(All))
        {
            n = Mix(n, f.Name.Length);
            n = Mix(n, (int)f.Attributes);
            n = Mix(n, f.IsStatic ? 1 : 0);
        }
        return n;
    }

    public static int FieldExtensions(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, T.GetFields(t).Length);
        n = Mix(n, T.GetFields(t, Private).Length);
        n = Mix(n, T.GetField(t, "Title")!.Name.Length);
        n = Mix(n, T.GetField(t, "secret", Private)!.Name.Length);
        return Mix(n, R.GetRuntimeField(t, "Title")!.FieldType == typeof(string) ? 1 : 0);
    }

    public static int Properties(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        var prop = t.GetProperty("Score")!;
        int n = Mix(x, (int)prop.Attributes);
        n = Mix(n, (int)prop.MemberType);
        n = Mix(n, prop.CanRead ? 1 : 0);
        n = Mix(n, prop.CanWrite ? 1 : 0);
        n = Mix(n, prop.IsSpecialName ? 1 : 0);
        n = Mix(n, prop.PropertyType == typeof(int) ? 1 : 0);
        n = Mix(n, prop.Name.Length);
        n = Mix(n, t.GetProperty("Answer", Private)!.CanWrite ? 1 : 0);
        n = Mix(n, t.GetProperty("Answer") == null ? 1 : 0);
        return Mix(n, t.GetProperty("Text") != prop ? 1 : 0);
    }

    public static int Accessors(int x)
    {
        var p = typeof(QueryFixtures.Example).GetProperty("Score")!;
        int n = Mix(x, p.GetAccessors().Length);
        n = Mix(n, p.GetAccessors(true).Length);
        n = Mix(n, p.GetGetMethod()!.Name.Length);
        n = Mix(n, p.GetGetMethod(true) == p.GetMethod ? 1 : 0);
        n = Mix(n, p.GetSetMethod() == null ? 1 : 0);
        n = Mix(n, p.GetSetMethod(true) == p.SetMethod ? 1 : 0);
        n = Mix(n, p.GetMethod!.IsPublic ? 1 : 0);
        return Mix(n, p.SetMethod!.IsPrivate ? 1 : 0);
    }

    public static int PropertyLists(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetProperties().Length);
        foreach (var p in t.GetProperties(All)) n = Mix(n, p.Name.Length);
        n = Mix(n, T.GetProperties(t).Length);
        n = Mix(n, T.GetProperties(t, Private).Length);
        n = Mix(n, T.GetProperty(t, "Text")!.Name.Length);
        n = Mix(n, T.GetProperty(t, "Answer", Private)!.Name.Length);
        return Mix(n, R.GetRuntimeProperty(t, "Score")!.Name.Length);
    }

    public static int Events(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        var e = t.GetEvent("Tick")!;
        int n = Mix(x, (int)e.Attributes);
        n = Mix(n, (int)e.MemberType);
        n = Mix(n, e.IsSpecialName ? 1 : 0);
        n = Mix(n, e.EventHandlerType == typeof(QueryFixtures.Changed) ? 1 : 0);
        n = Mix(n, e.Name.Length);
        n = Mix(n, t.GetEvent("Closed", All) != e ? 1 : 0);
        return Mix(n, t.GetEvent("Closed") == null ? 1 : 0);
    }

    public static int EventAccessors(int x)
    {
        var e = typeof(QueryFixtures.Example).GetEvent("Closed", All)!;
        int n = Mix(x, e.GetAddMethod() == null ? 1 : 0);
        n = Mix(n, e.GetAddMethod(true) == e.AddMethod ? 1 : 0);
        n = Mix(n, e.GetRemoveMethod() == null ? 1 : 0);
        n = Mix(n, e.GetRemoveMethod(true) == e.RemoveMethod ? 1 : 0);
        n = Mix(n, e.GetRaiseMethod() == null ? 1 : 0);
        return Mix(n, e.GetRaiseMethod(true) == e.RaiseMethod ? 1 : 0);
    }

    public static int EventLists(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetEvents().Length);
        foreach (var e in t.GetEvents(All)) n = Mix(n, e.Name.Length);
        n = Mix(n, T.GetEvents(t).Length);
        n = Mix(n, T.GetEvents(t, All).Length);
        n = Mix(n, T.GetEvent(t, "Tick")!.Name.Length);
        n = Mix(n, T.GetEvent(t, "Closed", All)!.Name.Length);
        return Mix(n, R.GetRuntimeEvent(t, "Tick")!.Name.Length);
    }

    public static int Methods(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        var m = t.GetMethod("Run")!;
        int n = Mix(x, m.Name.Length);
        n = Mix(n, (int)m.MemberType);
        n = Mix(n, m.IsPublic ? 1 : 0);
        n = Mix(n, m.DeclaringType == t ? 1 : 0);
        n = Mix(n, m.ReturnType == typeof(int) ? 1 : 0);
        var calc = t.GetMethod("CALCULATE", All | BindingFlags.IgnoreCase)!;
        n = Mix(n, calc != m ? 1 : 0);
        n = Mix(n, calc.IsStatic ? 1 : 0);
        return Mix(n, calc.IsPrivate ? 1 : 0);
    }

    public static int MethodLists(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        Type i = typeof(QueryFixtures.IMarker);
        int n = Mix(x, i.GetMethods().Length);
        foreach (var m in t.GetMethods(All)) n = Mix(n, m.Name.Length);
        n = Mix(n, T.GetMethods(i).Length);
        n = Mix(n, T.GetMethods(t, All).Length);
        n = Mix(n, T.GetMethod(t, "Run")!.Name.Length);
        return Mix(n, T.GetMethod(t, "Calculate", All)!.Name.Length);
    }

    public static int Constructors(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetConstructors().Length);
        foreach (var c in t.GetConstructors(All)) n = Mix(n, c.Name.Length);
        n = Mix(n, (int)t.TypeInitializer!.MemberType);
        n = Mix(n, t.TypeInitializer!.IsStatic ? 1 : 0);
        n = Mix(n, T.GetConstructors(t).Length);
        return Mix(n, T.GetConstructors(t, All).Length);
    }

    public static int NestedTypes(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetNestedTypes().Length);
        foreach (var nested in t.GetNestedTypes(All)) n = Mix(n, nested.Name.Length);
        n = Mix(n, T.GetNestedTypes(t, All).Length);
        return Mix(n, T.GetNestedType(t, "PublicNode", All)!.Name.Length);
    }

    public static int Interfaces(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = Mix(x, t.GetInterfaces().Length);
        n = Mix(n, T.GetInterfaces(t).Length);
        n = Mix(n, t.GetInterface("IMarker") == typeof(QueryFixtures.IMarker) ? 1 : 0);
        return Mix(n, t.GetInterface("QueryFixtures.isecond", true) == typeof(QueryFixtures.ISecond) ? 1 : 0);
    }

    public static int ModuleMembers(int x)
    {
        var module = typeof(QueryFixtures.Example).Module;
        int n = Mix(x, module.GetFields().Length);
        n = Mix(n, module.GetFields(All).Length);
        n = Mix(n, module.GetMethods().Length);
        n = Mix(n, module.GetMethods(All).Length);
        n = Mix(n, module.GetField("Missing") == null ? 1 : 0);
        n = Mix(n, module.GetField("Missing", All) == null ? 1 : 0);
        return Mix(n, module.GetMethod("Missing") == null ? 1 : 0);
    }

    public static int ImageTypes(int x)
    {
        var assembly = Assembly.GetExecutingAssembly();
        int n = Mix(x, assembly.GetTypes().Length == assembly.ManifestModule.GetTypes().Length ? 1 : 0);
        int count = 0;
        foreach (var t in assembly.GetExportedTypes()) if (t == typeof(QueryFixtures.Example)) count++;
        return Mix(n, count);
    }

    public static int ResolveTokens(int x)
    {
        Type type = typeof(QueryFixtures.Plain);
        var f = type.GetField("First")!;
        var m = type.GetMethod("Square")!;
        var module = type.Module;
        int n = Mix(x, module.ResolveField(f.MetadataToken) == f ? 1 : 0);
        n = Mix(n, module.ResolveMethod(m.MetadataToken)!.Name.Length);
        n = Mix(n, f.Module == module ? 1 : 0);
        return Mix(n, m.Module == module ? 1 : 0);
    }


    public static int Declared(int x)
    {
        var owner = typeof(QueryFixtures.Example).GetTypeInfo();
        int n = Mix(x, owner.AsType() == typeof(QueryFixtures.Example) ? 1 : 0);
        n = Mix(n, owner.GetDeclaredMethod("Calculate")!.IsStatic ? 1 : 0);
        n = Mix(n, owner.GetDeclaredField("secret")!.IsPrivate ? 1 : 0);
        n = Mix(n, owner.GetDeclaredProperty("Answer")!.CanRead ? 1 : 0);
        n = Mix(n, owner.GetDeclaredEvent("Closed")!.Name.Length);
        n = Mix(n, owner.GetDeclaredNestedType("HiddenNode")!.Name.Length);
        n = Mix(n, owner.GetDeclaredField("Origin") == null ? 1 : 0);
        return Mix(n, owner.GetDeclaredMethod("FromBase") == null ? 1 : 0);
    }

    public static int TypeRelations(int x)
    {
        var parent = typeof(QueryFixtures.Base).GetTypeInfo();
        var child = typeof(QueryFixtures.Example).GetTypeInfo();
        int n = Mix(x, parent.IsAssignableFrom(child) ? 1 : 0);
        n = Mix(n, child.IsAssignableFrom(parent) ? 1 : 0);
        n = Mix(n, T.IsAssignableFrom(typeof(QueryFixtures.Base), typeof(QueryFixtures.Example)) ? 1 : 0);
        return Mix(n, parent.IsAssignableFrom(null) ? 1 : 0);
    }

    public static int Current(int x)
    {
        var m = MethodBase.GetCurrentMethod()!;
        int n = Mix(x, m.Name.Length);
        n = Mix(n, m.IsStatic ? 1 : 0);
        n = Mix(n, m.DeclaringType == typeof(ReflectionQuery32Cases) ? 1 : 0);
        n = Mix(n, m.MetadataToken == typeof(ReflectionQuery32Cases).GetMethod("Current")!.MetadataToken ? 1 : 0);
        return n;
    }

    public static int InheritedIdentity(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        Type b = typeof(QueryFixtures.Base);
        var left = t.GetField("Origin")!;
        var right = b.GetField("Origin")!;
        int n = Mix(x, left == right ? 1 : 0);
        n = Mix(n, left.ReflectedType == t ? 1 : 0);
        n = Mix(n, left.HasSameMetadataDefinitionAs(right) ? 1 : 0);
        var fields = t.GetFields();
        fields[0] = right;
        n = Mix(n, fields[0].ReflectedType == b ? 1 : 0);
        fields[0] = left;
        n = Mix(n, fields[0].ReflectedType == t ? 1 : 0);
        return Mix(n, t.GetProperty("Inherited")!.CanWrite ? 1 : 0);
    }

    public static int AbsentMembers(int x)
    {
        Type t = typeof(QueryFixtures.Example);
        int n = x;
        try { n = Mix(n, t.GetField(null!, All)!.Name.Length); }
        catch (ArgumentNullException) { n = Mix(n, 1); }
        try { n = Mix(n, t.GetMethod(null!)!.Name.Length); }
        catch (ArgumentNullException) { n = Mix(n, 2); }
        try { n = Mix(n, t.GetProperty("Missing")!.CanRead ? 1 : 0); }
        catch (NullReferenceException) { n = Mix(n, 3); }
        try { n = Mix(n, t.Module.ResolveField(0)!.Name.Length); }
        catch (ArgumentOutOfRangeException) { n = Mix(n, 4); }
        try { n = Mix(n, t.Module.ResolveMethod(0)!.Name.Length); }
        catch (ArgumentException) { n = Mix(n, 5); }
        return n;
    }


    public static int EventDetails(int x)
    {
        var e = typeof(QueryFixtures.Example).GetEvent("Tick")!;
        int n = Mix(x, e.GetOtherMethods().Length);
        n = Mix(n, e.GetOtherMethods(true).Length);
        return Mix(n, e.IsMulticast ? 1 : 0);
    }

    public static int Overrides(int x)
    {
        var t = typeof(QueryFixtures.Child);
        var m = t.GetMethod("Visit")!;
        int n = Mix(x, m.DeclaringType == t ? 1 : 0);
        n = Mix(n, m.IsVirtual ? 1 : 0);
        n = Mix(n, m.GetBaseDefinition().DeclaringType == typeof(QueryFixtures.Parent) ? 1 : 0);
        n = Mix(n, R.GetRuntimeBaseDefinition(m) == m.GetBaseDefinition() ? 1 : 0);
        n = Mix(n, t.GetMethod("Separate")!.DeclaringType == t ? 1 : 0);
        var simple = t.GetMethod("Separate")!;
        return Mix(n, simple.GetBaseDefinition() == simple ? 1 : 0);
    }

    public static int OverloadErrors(int x)
    {
        Type t = typeof(QueryFixtures.Overloads);
        int n = x;
        try { n = Mix(n, t.GetMethod("Map")!.Name.Length); }
        catch (AmbiguousMatchException) { n = Mix(n, 1); }
        try { n = Mix(n, t.GetField("tag", All | BindingFlags.IgnoreCase)!.Name.Length); }
        catch (AmbiguousMatchException) { n = Mix(n, 2); }
        return n;
    }


    public static int Modules(int x)
    {
        var assembly = Assembly.GetExecutingAssembly();
        int n = Mix(x, assembly.GetModules().Length);
        n = Mix(n, assembly.GetLoadedModules().Length);
        foreach (var module in assembly.GetModules(x < 0))
            n = Mix(n, module == assembly.ManifestModule ? 1 : 0);
        foreach (var module in assembly.GetLoadedModules(x >= 0))
            n = Mix(n, module.ScopeName.Length);
        return n;
    }

    public static int AssemblyReferences(int x)
    {
        var assembly = Assembly.GetExecutingAssembly();
        var names = assembly.GetReferencedAssemblies();
        int n = Mix(x, names.Length);
        foreach (var name in names)
        {
            if (name.Name != "System.Runtime") continue;
            n = Mix(n, name.Name.Length);
            n = Mix(n, name.FullName.Length);
        }
        return n;
    }
}
