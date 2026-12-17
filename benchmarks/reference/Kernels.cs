using System;
using System.Runtime.CompilerServices;

// One call performs a fixed batch. No clock, output or runtime-specific profiler here.
public static class Kernels
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Clamp(int x, int top)
    {
        if (x < 0) return 0;
        if (x > top) return top;
        return x;
    }

    public static int Branch(int count, int seed)
    {
        int sum = 0;
        for (int i = 0; i < count; i++)
            sum = unchecked(sum + Clamp(((i * 73 + seed) & 255) - 64, 100));
        return sum;
    }

    public static int Arithmetic(int count, int seed)
    {
        uint x = (uint)seed;
        for (int i = 0; i < count; i++)
            x = unchecked(x * 1664525u + 1013904223u);
        return unchecked((int)x);
    }

    private static int Scale(int x) => (x * 3) ^ (x >> 2);
    private static readonly Func<int, int> Map = Scale;

    public static int Delegate(int count, int seed)
    {
        int sum = 0;
        var fn = Map;
        for (int i = 0; i < count; i++)
            sum = unchecked(sum + fn((i + seed) & 1023));
        return sum;
    }

    private sealed class Item(int value)
    {
        public readonly int Value = value;
    }

    private static readonly Item[] Roots = new Item[1024];

    public static int Allocate(int count, int seed)
    {
        int sum = 0;
        for (int i = 0; i < count; i++)
        {
            int slot = i & 1023;
            Roots[slot] = new Item(i ^ seed);
            sum = unchecked(sum + Roots[slot].Value);
        }
        return unchecked(sum + Roots[seed & 1023].Value);
    }

    // One op is a synthetic fixed tick over 64 cooldowns. Each batch resets the state.
    private static readonly int[] Remaining = new int[64];

    public static int Tick(int count, int seed)
    {
        int score = 0;
        for (int id = 0; id < 64; id++) Remaining[id] = (id + seed) & 3;
        for (int tick = 0; tick < count; tick++)
        {
            for (int id = 0; id < 64; id++)
            {
                if (Remaining[id] > 0)
                    Remaining[id]--;
                else if (((tick * 17 + id * 31 + seed) & 7) < 3)
                {
                    Remaining[id] = 2;
                    score += 5;
                }
            }
        }
        for (int id = 0; id < 64; id++)
            score = unchecked(score * 31 + Remaining[id]);
        return score;
    }
}
