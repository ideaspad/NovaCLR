using System;
using System.Runtime.CompilerServices;

namespace Kernel.Dynamic;

public static class Handles
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static RuntimeTypeHandle Pick(int x) => x > 0 ? typeof(int).TypeHandle : typeof(uint).TypeHandle;

    public static int Equal(int x)
    {
        RuntimeTypeHandle h = Pick(x);
        GC.Collect();
        return Type.GetTypeFromHandle(h) == typeof(int) ? 1 : 0;
    }

    public static int Different(int x)
    {
        RuntimeTypeHandle h = Pick(x);
        GC.Collect();
        return Type.GetTypeFromHandle(h) != typeof(int) ? 1 : 0;
    }

    public static int Native(int x) => Pick(x).Value == 0 ? -1 : x;
    public static int RefInt(int x)
    {
        TypedReference tr = __makeref(x);
        GC.Collect();
        return __reftype(tr) == typeof(int) ? 1 : 0;
    }

    public static int RefUnsigned(int x)
    {
        uint y = unchecked((uint)x);
        TypedReference tr = __makeref(y);
        GC.Collect();
        return __reftype(tr) == typeof(int) ? 1 : 0;
    }

    private static int ReadType(__arglist)
    {
        var iterator = new ArgIterator(__arglist);
        return Type.GetTypeFromHandle(iterator.GetNextArgType()) == typeof(int) ? 1 : 0;
    }

    public static int UIntVararg(int x) => ReadType(__arglist(unchecked((uint)x)));
    public static int IntVararg(int x) => ReadType(__arglist(x));

    private static int ReadSame(__arglist)
    {
        var cursor = new ArgIterator(__arglist);
        RuntimeTypeHandle first = cursor.GetNextArgType();
        GC.Collect();
        RuntimeTypeHandle second = cursor.GetNextArgType();
        return Type.GetTypeFromHandle(first) == Type.GetTypeFromHandle(second) ? 1 : 0;
    }

    public static int ArgOnly(int x) => ReadSame(__arglist(x));

    public static int RefOnly(int x)
    {
        uint y = unchecked((uint)x);
        TypedReference left = __makeref(x);
        TypedReference right = __makeref(y);
        return __reftype(left) != __reftype(right) ? 1 : 0;
    }
}
