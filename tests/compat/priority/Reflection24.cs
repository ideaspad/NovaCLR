using System;
using System.Runtime.InteropServices;

internal abstract class Reflection24Base
{
    public sealed class Leaf { }
    internal class Inner { }
}

[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
internal struct Reflection24Sequential
{
    public int Number;
}

[StructLayout(LayoutKind.Explicit, CharSet = CharSet.Auto)]
internal struct Reflection24Explicit
{
    [FieldOffset(0)] public int Number;
}

public static class Reflection24Cases
{
    private sealed class Detail { }

    public static int Attributes(int x)
    {
        Type t = x == 0 ? typeof(Reflection24Cases) :
            x < 0 ? typeof(Reflection24Base) : typeof(Detail);
        return x ^ (int)t.Attributes;
    }

    public static int Layout(int x)
    {
        Type t = x == 0 ? typeof(Reflection24Base) :
            x < 0 ? typeof(Reflection24Sequential) : typeof(Reflection24Explicit);
        return x ^ (t.IsAutoLayout ? 1 : 0) ^ (t.IsLayoutSequential ? 2 : 0)
            ^ (t.IsExplicitLayout ? 4 : 0) ^ (t.IsAnsiClass ? 8 : 0)
            ^ (t.IsUnicodeClass ? 16 : 0) ^ (t.IsAutoClass ? 32 : 0);
    }

    public static int Nested(int x)
    {
        Type t = x == 0 ? typeof(Reflection24Base.Inner) :
            x < 0 ? typeof(Reflection24Base.Leaf) : typeof(Detail);
        return x ^ (t.IsNested ? 1 : 0) ^ (t.IsNestedPrivate ? 2 : 0)
            ^ (t.IsNestedAssembly ? 4 : 0) ^ (t.IsNestedPublic ? 8 : 0)
            ^ (t.IsNotPublic ? 16 : 0) ^ (t.IsPublic ? 32 : 0);
    }

    public static int Local(int x)
    {
        Type t = x == 0 ? typeof(Reflection24Cases) :
            x < 0 ? typeof(Reflection24Base) : typeof(Reflection24Sequential);
        return x ^ (t.IsAbstract ? 1 : 0) ^ (t.IsSealed ? 2 : 0)
            ^ (t.IsClass ? 4 : 0) ^ (t.IsValueType ? 8 : 0)
            ^ (t.IsPublic ? 16 : 0) ^ (t.IsNotPublic ? 32 : 0)
            ^ (t.IsSpecialName ? 64 : 0) ^ (t.IsImport ? 128 : 0);
    }
}
