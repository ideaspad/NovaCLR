using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Start(int x)
    {
        if (x == int.MaxValue) return 97;
        if (x == -1) return 32 / unchecked(x + 1);
        throw null;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Replace(Exception e) => throw e;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Restore(Edi saved)
    {
        saved.Throw();
        return 29;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Wrap(Exception e)
    {
        Edi.Throw(e);
        return 33;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Swallow(Exception e)
    {
        try { return Replace(e); }
        catch (Exception nested) { return nested == e ? 1 : 0; }
    }
}
