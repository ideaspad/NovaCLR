using System;
using System.Globalization;

// This entry point is only run on the pinned .NET reference runtime.
if (Environment.Version != new Version(10, 0, 14))
    throw new InvalidOperationException("incorrect reference runtime");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Func<int, int>[] cases = [AssemblyCases.Definition, AssemblyCases.Isolated, AssemblyCases.Missing,
                           AssemblyCases.Parsed, AssemblyCases.Released, AssemblyCases.Streams];
int[] samples = [0, 1, -1, int.MinValue, int.MaxValue];
foreach (var test in cases)
{
    Console.Write("AssemblyCases\t" + test.Method.Name);
    foreach (int seed in samples)
        Console.Write("\t" + test(seed).ToString(CultureInfo.InvariantCulture));
    Console.WriteLine();
}
