#pragma warning disable CS8909
namespace Nova.Calli;

public static unsafe class Cases
{
    public sealed class Holder
    {
        public delegate* managed<int, int> Fn;
    }

    public struct Cell
    {
        public delegate* managed<int, int> Fn;
    }

    private static delegate* managed<int, int> s_fn;

    public static int Twice(int x) => x * 2;
    public static int Triple(int x) => x * 3;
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

    public static int Apply(int x, delegate* managed<int, int> fn) => fn(x);
    public static delegate* managed<int, int> Pick(int x) => x > 0 ? &Twice : &Triple;
    public static int PassParam(int x) => Apply(x, x > 0 ? &Twice : &Triple);
    public static int ReturnPick(int x) => Pick(x)(x);
    public static int FieldUse(int x)
    {
        var holder = new Holder { Fn = x > 0 ? &Twice : &Triple };
        return holder.Fn(x);
    }

    public static int StaticUse(int x)
    {
        s_fn = x > 0 ? &Twice : &Triple;
        return s_fn(x);
    }

    public static int StructUse(int x)
    {
        Cell cell = default;
        cell.Fn = x > 0 ? &Twice : &Triple;
        return cell.Fn(x);
    }

    public static int ArrUse(int x)
    {
        var table = new delegate* managed<int, int>[2];
        table[0] = &Twice;
        table[1] = &Triple;
        return table[x & 1](x);
    }

    public static int Compare(int x)
    {
        delegate* managed<int, int> a = &Twice;
        delegate* managed<int, int> b = x > 0 ? &Twice : &Triple;
        delegate* managed<int, int> z = default;
        return (a == b ? 1 : 0) + (a != z ? 2 : 0) + (b != z ? 4 : 0);
    }

    public static int NullDefault(int x)
    {
        delegate* managed<int, int> p = default;
        return p(x);
    }

    public static int NullField(int x)
    {
        var holder = new Holder();
        return holder.Fn(x);
    }

    public static int NullArray(int x)
    {
        var table = new delegate* managed<int, int>[1];
        return table[0](x);
    }

    public static int HigherOrder(int x)
    {
        delegate* managed<int, delegate* managed<int, int>, int> h = &Apply;
        return h(x, &Triple);
    }
}

public sealed class Receiver
{
    public int Instance(int x) => x;
}
