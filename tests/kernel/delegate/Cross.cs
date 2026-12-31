using System;

namespace Kernel.Delegates;

// Deliberately separate entry points. Invoke has no target construction.
public static class Cross
{
    private static Func<int, int> saved;

    private sealed class State(int seed)
    {
        private int value = seed;
        public int Add(int step) => value += step;
        public int Subtract(int step) => value -= step;
    }

    public static int Save(int seed)
    {
        var receiver = new State(seed);
        if (seed >= 0) saved = receiver.Add;
        else saved = receiver.Subtract;
        return seed;
    }

    public static int Invoke(int step)
    {
        GC.Collect();
        return saved is null ? 1000 + step : saved(step);
    }

    public static int Release(int value)
    {
        saved = null;
        GC.Collect();
        return value;
    }
}
