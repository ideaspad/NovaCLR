extern alias mirror;

namespace Linked;

// Neither Narrow enum occurs in this image. The second call crosses another
// assembly boundary with the declaring and method arguments exchanged.
public static class Route<T> where T : System.Enum
{
    public static U Forward<U>(T other, U left, U right, int flag) where U : System.Enum =>
        Route<U>.Reverse<T>(left, other, right, flag);

    public static T Reverse<U>(T left, U other, T right, int flag) where U : System.Enum =>
        Choice<T>.Take<U>(left, other, right, flag);

    public static T Same(T left, T right, int flag) => Choice<T>.Take<T>(left, left, right, flag);
}

public enum Edge : short { Sample = 1 }

public readonly struct Packet<T> where T : struct { }

#if REBASED
public class Holder<T> : Selection<T> where T : struct { }
#else
public class Holder<T> where T : struct
{
    public static T Select(T left, T right, int flag) => flag < 0 ? right : left;
    public static M Rotate<M>(M left, M right, int flag) where M : struct => flag < 0 ? left : right;
    public static int Tag(int n) => n - 3;
}
#endif

#if REBASED
public class Lookup<T, U> : Step<U, T, Edge> where T : System.Enum where U : struct { }
#else
// Keep the original MemberRef on Lookup. Only the replacement library
// resolves it through Step to Root in a separate assembly.
public class Lookup<T, U> where T : System.Enum
{
    public static T Pick<W>(T left, T right, W stamp, int flag) where W : System.Enum =>
        flag < 0 ? left : right;
}
#endif

// The caller supplies the pair. This image names neither the real framework
// pair nor its same-named counterpart in the second leaf.
public static class Shift<T> where T : struct
{
    public static T Move<U>(T left, T right, U mark, int flag) where U : struct
    {
        T selected = Turn<U>.Transfer<T>(left, right, mark, flag);
        return flag == -1 ? left : selected;
    }

    public static T Mirror<U>(T left, T right, U mark, int flag) where U : struct =>
        mirror::Linked.Turn<U>.Transfer<T>(left, right, mark, flag);

    public static U Back<U>(U left, U right, T mark, int flag) where U : struct =>
        Turn<U>.Restore<T>(left, right, mark, flag);

    public static T Same(T left, T right, int flag) =>
        Turn<T>.Transfer<T>(left, right, left, flag);
}
