#pragma warning disable SYSLIB0003, SYSLIB0005, SYSLIB0018
using System;
using System.Reflection;
using System.Runtime.CompilerServices;

namespace LocalMetadata
{
    internal class Record
    {
        public sealed class Child { }
        private sealed class Hidden { }
        internal sealed class Ω { }
    }
}

public static class Reflection32Cases
{
    public static int Names(int x)
    {
        Type type = x < 0 ? typeof(LocalMetadata.Record.Child) :
                    x == 0 ? typeof(LocalMetadata.Record.Ω) : typeof(Reflection32Cases);
        return x ^ type.Name.Length ^ (type.FullName!.Length << 7)
            ^ (type.Namespace == null ? 1 << 16 : type.Namespace.Length << 17)
            ^ (type.Name == "Ω" ? 1 << 27 : 0);
    }

    public static int Qualified(int x)
    {
        Type t = x < 0 ? typeof(LocalMetadata.Record) : typeof(LocalMetadata.Record.Child);
        var assembly = Assembly.GetAssembly(t)!;
        var name = Assembly.CreateQualifiedName(assembly.FullName, t.FullName);
        return x ^ name.Length ^ (t.AssemblyQualifiedName == name ? 1024 : 0)
            ^ (t.Assembly == assembly ? 2048 : 0)
            ^ (Type.GetType(name, true) == t ? 4096 : 0);
    }

    public static int Identity(int x)
    {
        Assembly image = Assembly.GetExecutingAssembly();
        var left = image.GetName();
        var right = image.GetName(x > 0);
        var other = new AssemblyName(x > 0 ? "elsewhere" : left.Name!);
        return x ^ (left.FullName == image.FullName ? 1 : 0) ^ (right.Name == left.Name ? 2 : 0)
            ^ (AssemblyName.ReferenceMatchesDefinition(left, other) ? 4 : 0)
            ^ (AssemblyName.ReferenceMatchesDefinition(left, right) ? 8 : 0);
    }

    public static int AssemblyFlags(int x)
    {
        var a = Assembly.GetExecutingAssembly();
        return x ^ (a.GlobalAssemblyCache ? 1 : 0) ^ (a.IsFullyTrusted ? 2 : 0)
            ^ (a.ReflectionOnly ? 4 : 0) ^ (int)a.HostContext ^ ((int)a.SecurityRuleSet << 5)
            ^ (a.ImageRuntimeVersion.Length << 9) ^ (a.GetManifestResourceNames().Length << 15);
    }

    public static int ModuleInfo(int x)
    {
        Assembly a = Assembly.GetExecutingAssembly();
        Module m = a.ManifestModule;
        var byName = a.GetModule(x < 0 ? "not-found.netmodule" : m.ScopeName);
        return x ^ m.MetadataToken ^ m.MDStreamVersion ^ (m.IsResource() ? 8 : 0)
            ^ (m.Assembly == a ? 16 : 0) ^ (byName == m ? 32 : 0)
            ^ (m != typeof(LocalMetadata.Record).Module ? 64 : 0)
            ^ (m.ModuleVersionId == Guid.Empty ? 128 : 0) ^ (m.Name == m.ScopeName ? 256 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Raise() => throw new Exception();

    public static int MethodModule(int x)
    {
        try { Raise(); }
        catch (Exception e) { return x ^ (e.TargetSite!.Module == typeof(Reflection32Cases).Module ? 11 : 19); }
        return 0;
    }

    public static int Nested(int x)
    {
        Type owner = typeof(LocalMetadata.Record);
        string name = x > 0 ? "Child" : x < 0 ? "Hidden" : "Ω";
        var visible = owner.GetNestedType(name);
        var hidden = owner.GetNestedType(name, BindingFlags.NonPublic);
        return x ^ (visible == null ? 1 : 0) ^ (hidden == null ? 2 : 0)
            ^ (owner.GetNestedType("child", BindingFlags.Public | BindingFlags.IgnoreCase) ==
                typeof(LocalMetadata.Record.Child) ? 4 : 0);
    }

    public static int TypeNames(int x)
    {
        string name = x < 0 ? "LocalMetadata.Record+Child" : "LocalMetadata.Record";
        return x ^ (Type.GetType(name) == null ? 1 : 0)
            ^ (Type.GetType(name, true)!.IsNested ? 2 : 0)
            ^ (Type.GetType("localmetadata.record", false, x > 0) != null ? 4 : 0)
            ^ (Type.GetType("System.String") == typeof(string) ? 8 : 0);
    }

    public static int ByAssembly(int x)
    {
        var a = Assembly.GetExecutingAssembly();
        string name = x < 0 ? "LocalMetadata.Record+Child" : "LocalMetadata.Record";
        return x ^ (a.GetType(name) == null ? 1 : 0) ^ (a.GetType(name, true)!.IsNested ? 2 : 0)
            ^ (a.GetType("localmetadata.record", false, x != 0) != null ? 4 : 0)
            ^ (a.GetType("System.String") == null ? 8 : 0);
    }

    public static int ByModule(int x)
    {
        var m = Assembly.GetExecutingAssembly().ManifestModule;
        string name = x < 0 ? "LocalMetadata.Record+Child" : "LocalMetadata.Record";
        return x ^ (m.GetType(name) == null ? 1 : 0) ^ (m.GetType(name, true)!.IsNested ? 2 : 0)
            ^ (m.GetType("localmetadata.record", false, x == 0) != null ? 4 : 0);
    }

    public static int ResolveLocal(int x)
    {
        Type t = x < 0 ? typeof(LocalMetadata.Record.Child) : typeof(LocalMetadata.Record);
        Module m = t.Module;
        return x ^ (m.ResolveType(t.MetadataToken) == t ? 7 : 0)
                 ^ (m.ResolveType(t.MetadataToken, null, null) == t ? 19 : 0);
    }

    public static int InvalidTypeToken(int x)
    {
        try { return typeof(LocalMetadata.Record).Module.ResolveType(x).MetadataToken; }
        catch (ArgumentOutOfRangeException) { return x ^ 1; }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int Missing(int x)
    {
        var a = typeof(Reflection32Cases).Assembly;
        try { return a.GetType(x == 0 ? null! : "LocalMetadata.Unknown", x > 0) == null ? 1 : 2; }
        catch (ArgumentNullException) { return x ^ 4; }
        catch (TypeLoadException) { return x ^ 8; }
    }

    public static int NonGeneric(int x)
    {
        Type t = x > 0 ? typeof(int) : typeof(LocalMetadata.Record);
        int result = x;
        try { result ^= t.GenericParameterPosition; }
        catch (InvalidOperationException) { result ^= 5; }
        try { result ^= (int)t.GenericParameterAttributes; }
        catch (InvalidOperationException) { result ^= 17; }
        return result;
    }

    public static int LegacyMetadataOnly(int x)
    {
        int result = x;
        try { _ = Assembly.ReflectionOnlyLoad("metadata"); }
        catch (PlatformNotSupportedException) { result ^= 1; }
        try { _ = Assembly.ReflectionOnlyLoadFrom("metadata.dll"); }
        catch (PlatformNotSupportedException) { result ^= 2; }
        try { _ = Assembly.ReflectionOnlyLoad(new byte[1]); }
        catch (PlatformNotSupportedException) { result ^= 4; }
        try { _ = Type.ReflectionOnlyGetType("LocalMetadata.Record", false, x > 0); }
        catch (PlatformNotSupportedException) { result ^= 8; }
        return result;
    }
    public static int ResolveString(int x)
    {
        var m = Assembly.GetExecutingAssembly().ManifestModule;
        try { return m.ResolveString(x == 0 ? 0x70000001 : x).Length ^ x; }
        catch (ArgumentOutOfRangeException) { return x ^ 17; }
        catch (ArgumentException) { return x ^ 34; }
    }

    public static int ResolveInvalidType(int x)
    {
        var m = Assembly.GetExecutingAssembly().ManifestModule;
        int token = x == 0 ? 0x02000001 : x > 0 ? 0x02ffffff : 0x02000000;
        try { return m.ResolveType(token).MetadataToken; }
        catch (ArgumentOutOfRangeException) { return x ^ 17; }
        catch (ArgumentException) { return x ^ 34; }
    }

    public static int EmptyNames(int x)
    {
        var a = Assembly.GetExecutingAssembly();
        int flags = 0;
        try { if (a.GetType("") == null) flags |= 1; }
        catch (ArgumentException) { flags |= 2; }
        try { if (a.ManifestModule.GetType("") == null) flags |= 4; }
        catch (ArgumentException) { flags |= 8; }
        try { if (Type.GetType("") == null) flags |= 16; }
        catch (ArgumentException) { flags |= 32; }
        try { if (a.GetModule("") == null) flags |= 64; }
        catch (ArgumentException) { flags |= 128; }
        return x ^ flags;
    }

    public static int QualifiedNulls(int x)
    {
        var a = Assembly.CreateQualifiedName(null!, "name");
        var b = Assembly.CreateQualifiedName("id", null!);
        return x ^ a.Length ^ (b.Length << 5);
    }

    public static int NestedVisibility(int x)
    {
        var t = typeof(LocalMetadata.Record);
        var f = x < 0 ? BindingFlags.Public : BindingFlags.NonPublic;
        return x ^ (t.GetNestedType("Hidden", f) != null ? 1 : 0)
            ^ (t.GetNestedType("Child", f) != null ? 2 : 0)
            ^ (t.GetNestedType("Ω", f) != null ? 4 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Caller() => Assembly.GetCallingAssembly() == Assembly.GetExecutingAssembly() ? 7 : 13;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FromCaller(int x) => Caller() ^ x;

    public static int CaseInsensitive(int x)
    {
        var a = Assembly.GetExecutingAssembly();
        var m = a.GetModule("PRIORITY.DLL");
        var b = new AssemblyName("PRIORITY");
        return x ^ (m == null ? 1 : 0) ^ (AssemblyName.ReferenceMatchesDefinition(a.GetName(), b) ? 2 : 0);
    }

    public static int CoreArray(int x)
    {
        var t = new int[1].GetType();
        int value = t.GetArrayRank() ^ (t == typeof(int).MakeArrayType() ? 2 : 0);
        try { value ^= typeof(int).GetArrayRank(); }
        catch (ArgumentException) { value ^= 4; }
        return x ^ value;
    }
    public static int MemberDefinitions(int x)
    {
        Type left = typeof(LocalMetadata.Record);
        Type right = x < 0 ? typeof(LocalMetadata.Record.Child) : typeof(LocalMetadata.Record);
        int flags = left.HasSameMetadataDefinitionAs(right) ? 1 : 0;
        if ((MemberInfo)left == (MemberInfo)right) flags |= 2;
        if ((MemberInfo)left != (MemberInfo)right) flags |= 4;
        try { _ = right.HasSameMetadataDefinitionAs(null!); }
        catch (ArgumentNullException) { flags |= 8; }
        return x ^ flags;
    }

    public static int MethodDefinitions(int x)
    {
        try { Raise(); }
        catch (Exception e)
        {
            var method = e.TargetSite!;
            Type owner = typeof(Reflection32Cases);
            return x ^ (method.HasSameMetadataDefinitionAs(e.TargetSite!) ? 1 : 0)
                ^ (method.HasSameMetadataDefinitionAs(owner) ? 2 : 0)
                ^ ((MemberInfo)method != (MemberInfo)owner ? 4 : 0)
                ^ (owner.HasSameMetadataDefinitionAs(method) ? 8 : 0);
        }
        return -1;
    }

    private ref struct View { }

    public static int ByRefLike(int x)
    {
        Type t = x < 0 ? typeof(View) : typeof(LocalMetadata.Record);
        return x ^ (t.IsByRefLike ? 1 : 0) ^ (t.IsValueType ? 2 : 0)
            ^ (t.DeclaringType == typeof(Reflection32Cases) ? 4 : 0);
    }

    public static int NestedModule(int x)
    {
        var t = typeof(LocalMetadata.Record);
        return x ^ (t.Module == t.Assembly.ManifestModule ? 17 : 0)
            ^ (t.Module.ModuleVersionId == t.Assembly.ManifestModule.ModuleVersionId ? 23 : 0);
    }

    public static int EmptyAssemblyName(int x)
    {
        var empty = new AssemblyName();
        var other = x < 0 ? new AssemblyName() : new AssemblyName("other");
        try { return AssemblyName.ReferenceMatchesDefinition(empty, other) ? 1 : 2; }
        catch (ArgumentNullException) { return 3; }
    }

}
