namespace Linked;

public static class Leaf
{
#if MISMATCH
    public static int Guard(int x) => checked(x + 1);
#else
    public static void Guard(int x)
    {
        _ = checked(x + 1);
    }
#endif

    public static nint Native(nint x) => x >> 7;
    public static nuint Native(nuint x) => x >> 9;

    public static ulong Mix(ulong x, float y, double z) => (x >> 13) + (ulong)(y * 2) + (ulong)(z * 4);
#if MISMATCH
    public static long Mix(long x, double y, float z) => x + (long)y - (long)z;
#else
    public static long Mix(long x, float y, double z) => (x >> 11) - (long)(y * 4) + (long)(z * 2);
#endif

    public static T Pick<T, U>(T left, U other, T right, int flag)
#if MISMATCH
        where U : class
#endif
        => flag < 0 ? left : right;

    public static T Swap<T, U>(T first, U other, T second, int flag) =>
        Select<U, T>(other, first, second, flag);

    private static U Select<T, U>(T other, U first, U second, int flag) =>
        flag > 0 ? second : first;
}

public static class GenericOwner<T>
{
    public static T Echo(T x) => x;

    public static T Pick<U>(T first, U other, T second, int flag) =>
        flag < 0 ? first : second;

    public static T Forward<U>(T first, U other, T second, int flag) =>
        GenericOwner<U>.Take<T>(other, first, second, flag);

    public static U Take<U>(T other, U first, U second, int flag) =>
        flag > 0 ? first : second;
}

public static class Sizes<T> where T : unmanaged
{
#if MISMATCH
    public static unsafe long Combine<U>(int x) where U : unmanaged =>
#else
    public static unsafe int Combine<U>(int x) where U : unmanaged =>
#endif
        x * sizeof(T) + sizeof(U);

    public static int Forward<U>(int x) where U : unmanaged, System.Enum =>
        EnumWidth.Measure<U>(x);

    public static unsafe int Stride<U>(int x) where U : unmanaged =>
        x * sizeof(T) + sizeof(nint) + sizeof(U) * sizeof(nuint);
}

public enum Narrow : byte { One = 1 }
public enum Wide : ulong { Two = 2 }

public static class EnumWidth
{
    public static unsafe int Measure<U>(int x) where U : unmanaged, System.Enum =>
        x * 13 + sizeof(U);
}

public enum Peer : byte { Three = 3 }

public static class Relation<T> where T : System.Enum
{
    public static int Forward<U>(int x)
#if MISMATCH
        where U : T
#else
        where U : System.Enum
#endif
        => Relation<U>.Reverse<T>(x);

    public static int Reverse<U>(int x) where U : System.Enum => x * 17 + 3;
}

public static class Choice<T> where T : System.Enum
{
    public static T Take<U>(T first, U other, T second, int flag)
#if MISMATCH
        where U : T
#else
        where U : System.Enum
#endif
#if MIRROR
        => flag < 0 ? second : first;
#else
        => flag < 0 ? first : second;
#endif

    // Conditional updates force a real !!0 local in optimized IL.
    public static U Return<U>(T other, U left, U right, int flag)
        where U : System.Enum
    {
        U result = left;
        if ((flag & 1) != 0) result = right;
        if (flag < 0) result = left;
        return flag > 5 ? right : result;
    }

    public static T Choose<U>(T left, T right, U other, int flag) where U : System.Enum
    {
        T result = left;
        if (flag < 0) result = right;
        if (flag == 1) result = right;
        return result;
    }
}

public class Selection<T>
#if MISMATCH
    where T : System.Enum
#else
    where T : struct
#endif
{
    public static T Select(T left, T right, int flag)
    {
        T result;
        if ((flag & 1) != 0) result = left;
        else result = right;
        return result;
    }

    public static M Rotate<M>(M left, M right, int flag) where M : struct
    {
        M result;
        if ((flag & 2) == 0) result = right;
        else result = left;
        return result;
    }

    public static int Tag(int n) => n + 3;
}

public class Root<P, T, U, V> where P : unmanaged where T : System.Enum
    where U : unmanaged, System.Enum where V : unmanaged, System.Enum
{
    public static unsafe T Pick<W>(T left, T right, W stamp, int flag)
#if MISMATCH
        where W : T
#else
        where W : System.Enum
#endif
        => (flag & 15) < sizeof(P) + sizeof(U) + sizeof(V) ? left : right;
}

public class Step<X, Y, Z> : Root<byte, Y, Z, Wide>
    where Y : System.Enum where Z : unmanaged, System.Enum { }

#if VIA_BASE
// Compile Shift against Turn<T> directly. In this replacement assembly the
// method is inherited through two different owner parameter lists.
public class Turn<T> : Permute<T, Wide> { }
public class Permute<X, Y> : InheritedTurn<Y, X, Narrow, X> { }

public class InheritedTurn<First, T, Third, Again>
{
    public static U Transfer<U>(U left, U right, T keep, int flag)
#if MISMATCH
        where U : T
#endif
    {
        U value = Finish<U>.Pick<T>(left, right, keep, flag);
        return flag == -3 ? right : value;
    }

    public static T Restore<U>(T left, T right, U keep, int flag) =>
        Finish<T>.Pick<U>(right, left, keep, flag);
}

public static class Finish<T>
{
    public static T Pick<U>(T left, T right, U keep, int flag)
    {
        T result;
#if MIRROR
        if ((flag & 4) != 0) result = left;
        else result = right;
#else
        if ((flag & 4) != 0) result = right;
        else result = left;
#endif
        return result;
    }
}
#else
public static class Turn<T>
{
    public static U Transfer<U>(U left, U right, T keep, int flag)
#if MISMATCH
        where U : T
#endif
    {
#if MIRROR
        return (flag & 2) == 0 ? left : right;
#else
        return (flag & 2) == 0 ? right : left;
#endif
    }

    public static T Restore<U>(T left, T right, U keep, int flag) =>
        (flag & 1) != 0 ? left : right;
}
#endif
