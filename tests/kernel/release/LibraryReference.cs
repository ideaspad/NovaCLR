// Independent reference for the unmodified Math.NET Numerics v5.0.0 utility.
using System;
using MathNet.Numerics;

Console.WriteLine("method,input,result");
foreach (var n in new[] { 0, 1, 7, 15, 30 })
    Console.WriteLine($"PowerOfTwo,{n},{Euclid.PowerOfTwo(n)}");
foreach (var n in new[] { 1, 2, 3, 31, 1024, 65537, int.MaxValue })
    Console.WriteLine($"Log2,{n},{Euclid.Log2(n)}");
foreach (var n in new[] { 0, 1, 2, 3, 31, 65537, 1 << 30 })
    Console.WriteLine($"CeilingToPowerOfTwo,{n},{Euclid.CeilingToPowerOfTwo(n)}");
