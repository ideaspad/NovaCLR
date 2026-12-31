namespace Pinned;

public static unsafe class Cases
{
    private struct Pair { public int X; public int Y; }

    public static int Scalar(int x)
    {
        int[] values = [x, 2];
        fixed (int* p = &values[0]) return p[0] + p[1];
    }

    public static int PinnedArray(int x)
    {
        int[] values = [x, 2];
        fixed (int* p = values) return p[0] + p[1];
    }

    public static int Aggregate(int x)
    {
        Pair[] values = [new Pair { X = x, Y = 2 }];
        fixed (Pair* p = &values[0]) return p->X + p->Y;
    }

    private static int Identity(int x) => x;

    public static int Indirect(int x)
    {
        delegate* managed<int, int> f = &Identity;
        return f(x);
    }

    public static int Plain(int x) => x + 2;
}


