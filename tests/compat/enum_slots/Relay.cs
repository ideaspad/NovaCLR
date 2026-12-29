extern alias mirror;

using Shared;
using Other = mirror::Shared.Code;

namespace Slots;

public static class Hop<T> where T : struct
{
    public static Other Switch<U>(Code mark, Other a, Other b, int flag) where U : struct
    {
        Other choice = Pair<U>.Cross<T>(mark, a, b, flag);
        return Choice.Pick<U>(choice, b, flag + 1);
    }

    public static Code Back<U>(Code a, Code b, int flag) where U : struct =>
        Choice.Pick<U>(a, b, flag);

    public static Other Back<U>(Other a, Other b, int flag) where U : struct =>
        Choice.Pick<U>(a, b, flag);

    public static Own Local(Own a, Own b, int flag) => Choice.Pick<T>(a, b, flag);
}
