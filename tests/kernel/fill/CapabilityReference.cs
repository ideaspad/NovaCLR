using System;
using Unrelated;

Console.WriteLine("method,input,result");
foreach (int input in new[] { 7, -3 })
{
    Console.WriteLine($"NumberFill,{input},{Exercises.NumberFill(input)}");
    Console.WriteLine($"NestedFill,{input},{Exercises.NestedFill(input)}");
}
