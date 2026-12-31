namespace Nova.Calli;

public static unsafe class Cases
{
    public static int Twice(int x) => x * 2;
    public static uint Unsigned(uint x) => x * 2;
    public static int Distinct(uint x) => unchecked((int)x);
    public static uint BadReturn(int x) => unchecked((uint)x);
    public static int Plus(int x, int y) => x + y;
    public static int Unit() => 17;
    public static T Identity<T>(T x) => x;
    public static int Managed(int x) => ((delegate* managed<int, int>)&Twice)(x);
    public static int Closed(int x) => ((delegate* managed<int, int>)&Identity<int>)(x);
    public static int Empty(int x) => ((delegate* managed<int>)&Unit)() + x;
    public static int Local(int x)
    {
        delegate* managed<int, int> p = &Twice;
        return p(x) + p(x + 1);
    }

    public static int Native(int x) => ((delegate* unmanaged[Cdecl]<int, int>)(nint)x)(x);
    public static int Raw(int x) => ((delegate* managed<int, int>)(nint)x)(x);
    public static int Erased(int x)
    {
        delegate* managed<uint, uint> p = &Unsigned;
        return ((delegate* managed<int, int>)p)(x);
    }

    [System.Runtime.InteropServices.UnmanagedCallersOnly]
    public static int UnmanagedTarget(int x) => x;

    public static int Branch(int x)
    {
        delegate* managed<int, int> p = &Twice;
        if (x > 0) p = &Managed;
        return p(x);
    }

    public static int Pointer(int* p) => *p;
    public static int Naked(int x) => ((delegate* managed<int*, int>)&Pointer)(&x);
    public static T Generic<T>(T x) => ((delegate* managed<T, T>)&Identity<T>)(x);
    public static int UseGeneric(int x) => Generic<int>(x);
}

public sealed class Receiver
{
    public int Instance(int x) => x;
}
