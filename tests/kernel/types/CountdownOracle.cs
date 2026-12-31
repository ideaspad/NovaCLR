using Boundary;
using System;

foreach (var f in new Func<int, int>[] {
    Countdowns.Zero, Countdowns.Two, Countdowns.Three, Countdowns.Four, Countdowns.Alternating,
    Countdowns.Rebound, Countdowns.Equal, Countdowns.NoGrowth,
    Countdowns.Weak, Countdowns.WeakFirst, Countdowns.Merged, Cases.MethodGrowth,
    Countdowns.Mutual, Countdowns.Instance, Countdowns.Writes
}) {
    foreach (var x in new[] {0, 3, 4})
        Console.WriteLine($"{f.Method.Name} {x} {f(x)}");
}
