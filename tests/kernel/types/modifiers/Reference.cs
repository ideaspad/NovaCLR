using System;
using Inputs;

static class Reference
{
    static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
        foreach (int x in new[] { -11, 0, 73, int.MinValue, int.MaxValue })
        {
            Console.WriteLine($"Inputs.Cases Generic {x} {Cases.Generic(x)}");
            Console.WriteLine($"Inputs.Cases Combine {x} {Cases.Combine(x)}");
            Console.WriteLine($"Inputs.Cases Nominal {x} {Cases.Nominal(x)}");
        }
    }
}
