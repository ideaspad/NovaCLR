using Base;
using First;

namespace Second;

public static class Holder
{
    public static readonly string Copy;
    public static readonly string Alias;
    public static readonly string Local;

    static Holder()
    {
        Copy = First.Holder.Copy;
        Alias = Leaf.Seed;
        Local = new string('k', 9);
        ++Counter.Runs;
        Counter.Trace = Counter.Trace * 10 + 3;
    }
}
