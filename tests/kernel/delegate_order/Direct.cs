using System;
using Signals;

foreach (var input in new[] { 4, -1, 0, 7, 2 })
{
    Console.WriteLine($"Signals.Pipeline Combine {input} {Pipeline.Combine(input)}");
    Console.WriteLine($"Signals.Calls Chain {input} {Calls.Chain(input)}");
    Console.WriteLine($"Signals.Calls Capacity {input} {Calls.Capacity(input)}");
    Console.WriteLine($"Signals.Calls CombinedAlias {input} {Calls.CombinedAlias(input)}");
    Console.WriteLine($"Signals.Calls Keep {input} {Calls.Keep(input)}");
    Console.WriteLine($"Signals.Calls Unwind {input} {Calls.Unwind(input)}");
    Console.WriteLine($"Signals.Calls Remove {input} {Calls.Remove(input)}");
}
