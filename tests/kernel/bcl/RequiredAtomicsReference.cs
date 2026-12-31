using System;
using Unrelated;

Console.WriteLine("method,input,result");
foreach (int x in new[] { 37, -5 })
{
    Console.WriteLine($"Swap,{x},{RequiredAtomics.Swap(x)}");
    Console.WriteLine($"SwapIf,{x},{RequiredAtomics.SwapIf(x)}");
    Console.WriteLine($"Add,{x},{RequiredAtomics.Add(x)}");
    Console.WriteLine($"Fence,{x},{RequiredAtomics.Fence(x)}");
}
