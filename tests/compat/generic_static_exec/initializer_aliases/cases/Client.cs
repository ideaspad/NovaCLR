using System;
using System.Runtime.CompilerServices;

static class Local
{
    public static readonly int Value;
    static Local()
    {
        Value = Source.Failing.Number;
    }
}

public static class Guest
{
    // Keep JIT resolution of each module inside a protected call.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadDirect() => Source.Failing.Number;
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadOuter() => Transit.Middle.Value;

    private static TypeInitializationException Direct()
    {
        try { ReadDirect(); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException Outer()
    {
        try { ReadOuter(); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException Here()
    {
        try { _ = Local.Value; }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    public static int Prime(int n)
    {
        TypeInitializationException fault = n == 0 ? Direct() : n == 1 ? Outer() : Here();
        Exception cause = fault.InnerException;
        if (cause is TypeInitializationException) cause = cause.InnerException;
        return cause is DivideByZeroException ? 1 : cause is OverflowException ? 2 : -1;
    }

    public static int Compare(int n)
    {
        TypeInitializationException first = n == 0 ? Direct() : n == 1 ? Outer() : Here();
        GC.Collect();
        TypeInitializationException direct = Direct();
        TypeInitializationException outer = Outer();
        TypeInitializationException local = Here();
        GC.Collect();
        if (!ReferenceEquals(first, n == 0 ? direct : n == 1 ? outer : local)) return -10;
        if (ReferenceEquals(outer, local) || ReferenceEquals(direct, local)) return -11;
        if (outer.InnerException is not TypeInitializationException ||
            local.InnerException is not TypeInitializationException) return -12;
        int mask = 0;
        if (ReferenceEquals(outer.InnerException, direct)) mask |= 1;
        if (ReferenceEquals(outer.InnerException.InnerException, direct.InnerException)) mask |= 2;
        if (ReferenceEquals(local.InnerException, direct)) mask |= 4;
        if (ReferenceEquals(local.InnerException.InnerException, direct.InnerException)) mask |= 8;
        if (ReferenceEquals(outer.InnerException, local.InnerException)) mask |= 16;
        if (ReferenceEquals(outer.InnerException.InnerException, local.InnerException.InnerException)) mask |= 32;
        if (direct.InnerException is DivideByZeroException) mask |= 64;
        if (direct.InnerException is OverflowException) mask |= 128;
        return mask;
    }

    public static int ForeignData(int n) => Here().InnerException.Data.Count + n;
}
