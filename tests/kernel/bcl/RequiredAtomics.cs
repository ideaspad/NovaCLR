using System.Threading;

namespace Unrelated;

public static class RequiredAtomics
{
    public static int Swap(int x)
    {
        int value = x;
        return Interlocked.Exchange(ref value, 9) + value;
    }

    public static int SwapIf(int x)
    {
        int value = x;
        return Interlocked.CompareExchange(ref value, 9, x) + value;
    }

    public static int Add(int x)
    {
        int value = x;
        return Interlocked.Add(ref value, 9);
    }

    public static int Fence(int x)
    {
        Interlocked.MemoryBarrier();
        return x + 9;
    }
}
