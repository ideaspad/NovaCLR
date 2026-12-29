using Linked;

public static class GenericCaller
{
    public static int Local(int x) => LeafGeneric.Echo<int>(x);
    public static int Echo(int x) => MiddleGeneric.Echo<int>(x);
    public static int Constrained(int x) => MiddleGeneric.Constrained<int>(x);
    public static int Sum(int x) => MiddleGeneric.Sum<int>(x, 1);
    public static int Rotate(int x) => MiddleGeneric.Rotate<int, int>(x, 5, unchecked(-x), x & 7);
    public static int Last(int x) =>
        MiddleGeneric.Last<int, int, int, int, int, int, int, int>(x, 2, 3, 4, 5, 6, 7, 8);
}
