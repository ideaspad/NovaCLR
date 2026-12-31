using System;
using Unrelated;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
foreach (var test in new Func<int,int>[] {Ownership.Graph, Ownership.Numeric, Ownership.Boundary, Ownership.Partial})
{
    foreach (var input in new[] {17, -4})
        Console.WriteLine($"{test.Method.Name} {input} {test(input)}");
}
