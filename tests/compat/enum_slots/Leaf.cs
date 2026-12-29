extern alias mirror;

using Shared;
using Other = mirror::Shared.Code;

namespace Slots;

public enum Own : short { First = 1 }

public static class Choice
{
    public static I8 Pick<T>(I8 a, I8 b, int flag) where T : struct
    {
        I8 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static U8 Pick<T>(U8 a, U8 b, int flag) where T : struct
    {
        U8 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static I16 Pick<T>(I16 a, I16 b, int flag) where T : struct
    {
        I16 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static U16 Pick<T>(U16 a, U16 b, int flag) where T : struct
    {
        U16 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static Code Pick<T>(Code a, Code b, int flag) where T : struct
    {
        Code local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static U32 Pick<T>(U32 a, U32 b, int flag) where T : struct
    {
        U32 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static I64 Pick<T>(I64 a, I64 b, int flag) where T : struct
    {
        I64 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static U64 Pick<T>(U64 a, U64 b, int flag) where T : struct
    {
        U64 local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static Other Pick<T>(Other a, Other b, int flag) where T : struct
    {
        Other local;
        if (flag > 0) local = a;
        else local = b;
        return local;
    }

    public static Peer Pick<T>(Peer a, Peer b, int flag) where T : struct
    {
        Peer local;
        if (flag == 0) local = a;
        else local = b;
        return local;
    }

    public static Own Pick<T>(Own a, Own b, int flag) where T : struct
    {
        Own local;
        if (flag < 0) local = a;
        else local = b;
        return local;
    }

    public static int Guard<T>(Packet x) => x.Field;
}

public static class Pair<T> where T : struct
{
    public static Other Cross<U>(Code mark, Other left, Other right, int flag)
#if STRICT
        where U : struct, System.Enum
#else
        where U : struct
#endif
    {
        Other chosen;
        if ((int)mark < flag) chosen = left;
        else chosen = right;
        return chosen;
    }

#if WRONG
    public static Code Original<U>(Other value, int flag) => (Code)((int)value - flag);
#else
    public static Code Original<U>(Code value, int flag) => (Code)((int)value + flag);
#endif

    public static int Local<U>(int x)
    {
        U8 chosen;
        if (x < 0) chosen = (U8)(x - 18);
        else chosen = (U8)(x + 9);
        return (int)chosen + x;
    }
}

public static class Calendar<T> where T : struct, System.Enum
{
    public static System.DayOfWeek PickDay<U>(T marker, U peer, System.DayOfWeek a, System.DayOfWeek b, int flag)
        where U : struct, System.Enum
    {
        System.DayOfWeek day;
        if (flag < 0) day = a;
        else day = b;
        return day;
    }

    public static System.DateTimeKind PickDay<U>(T marker, U peer, System.DateTimeKind a, System.DateTimeKind b,
                                                 int flag) where U : struct, System.Enum
    {
        System.DateTimeKind kind;
        if (flag <= 0) kind = b;
        else kind = a;
        return kind;
    }
}
