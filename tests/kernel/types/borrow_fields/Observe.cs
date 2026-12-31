using System;
using System.Runtime.CompilerServices;
using Slots;

class Observe
{
    public static void Main()
    {
        Console.WriteLine($"word {IntPtr.Size} bundle {Unsafe.SizeOf<Bundle>()} nested {Unsafe.SizeOf<Nested>()}");
        foreach (var x in new[] { 0, -1, int.MinValue, int.MaxValue }) Console.WriteLine($"{x} {Sample.Transfer(x)}");
        foreach (var x in new[] { 0, -1, int.MinValue, int.MaxValue }) Console.WriteLine($"{x} {Sample.Retain(x)}");
        foreach (var x in new[] { 0, -1, int.MinValue, int.MaxValue }) Console.WriteLine($"{x} {Sample.ReturnLocal(x)}");
        foreach (var x in new[] { 0, -1, int.MinValue, int.MaxValue }) Console.WriteLine($"{x} {Sample.ReturnCopy(x)}");
        foreach (var x in new[] { 0, -1, int.MinValue, int.MaxValue }) Console.WriteLine($"{x} {Sample.ReturnRef(x)}");
    }
}
