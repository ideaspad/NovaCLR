// Runs in a separate Microsoft process before the native drivers are started.
using System;
using Nova.Tests;

internal static class Oracle
{
    private static int Main()
    {
        foreach (int x in new[] { int.MinValue, -1, 0, 1, 4, 10, 11, int.MaxValue })
        {
            int expected = Math.Clamp(x, 0, 10);
            if (KernelCases.Clamp(x) != expected || Probe.Clamp(x, 10) != expected)
                throw new InvalidOperationException($"Clamp({x})");
        }
        for (int i = 0; i < 128; ++i)
        {
            int input = 1000 + i % 9;
            foreach (string group in new[] { "Short", "Dense" })
            {
                string name = group + i;
                int expected = 2000 + (group == "Short" ? i : 10 * i) + i % 9;
                var method = typeof(Work).GetMethod(name) ?? throw new MissingMethodException(name);
                var call = method.CreateDelegate<Func<int, int>>();
                if (call(input) != expected) throw new InvalidOperationException(name);
            }
        }
        Console.WriteLine("Independent reference: 16 Clamp calls and 256 Work results OK");
        return 0;
    }
}
