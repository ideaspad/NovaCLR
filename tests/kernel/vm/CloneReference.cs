using System;
using Independent;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException("Unexpected reference runtime");
foreach (var function in new Func<int,int>[] { CloneCases.Class, CloneCases.Numbers, CloneCases.Empty,
                                             CloneCases.References, CloneCases.Batches })
{
    foreach (var input in new int[] {7, -3})
        Console.WriteLine($"{function.Method.Name} {input} {function(input)}");
}
