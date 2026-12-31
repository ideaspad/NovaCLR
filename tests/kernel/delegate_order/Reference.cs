using System;
using Signals;

foreach (int i in new[] { 0, 5, -2 })
{
    Console.WriteLine($"Bound,{i},{Pipeline.Bound(i)}");
    Console.WriteLine($"Variance,{i},{Pipeline.Variance(i)}");
}
Pipeline.Open = typeof(Counter).GetMethod(nameof(Counter.Add)).CreateDelegate<OpenStep>();
Console.WriteLine($"OpenCall,8,{Pipeline.OpenCall(8)}");
Pipeline.Save(10);
Pipeline.Current = Pipeline.First + Pipeline.Second + Pipeline.First;
foreach (int i in new[] { 4, -1, 3 })
    Console.WriteLine($"Invoke,{i},{Pipeline.Invoke(i)}");
Pipeline.BindEdits(5);
Pipeline.Updates = Pipeline.Earlier + Pipeline.Later + Pipeline.Earlier;
foreach (int i in new[] { 4, -1, 3 })
    Console.WriteLine($"EditCall,{i},{Pipeline.EditCall(i)}");
Console.WriteLine($"Combine,4,{Pipeline.Combine(4)}");
