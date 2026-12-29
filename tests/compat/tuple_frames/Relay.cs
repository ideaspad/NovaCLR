using System.Runtime.CompilerServices;
namespace Transfer;
public static class Route<T> where T : struct, ITuple
{
    public static T Through(T left, T right, int flag)
    {
        T value = Selection.Pick<T>(left, right, flag);
        return Holder<T>.Choose(value, right, flag + 1);
    }

    public static U Combine<U>(T marker, U left, U right, int flag) where U : struct, ITuple
    {
        _ = Selection.Pick(marker, marker, flag);
        return Holder<U>.Choose(right, left, flag);
    }
}

public static class PairRoute<A, B> where A : struct, ITuple where B : struct, ITuple
{
    public static B ChooseBoth(A marker, B left, B right, int flag)
    {
        _ = Selection.Pick(marker, marker, flag);
        return Selection.Pick(left, right, flag);
    }
}
