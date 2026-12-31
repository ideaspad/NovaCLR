using System;
using System.Runtime.CompilerServices;
using EmptyHierarchy;

class Observe
{
    static void Check<T>()
    {
        var values = new Stamp<T>[2];
        Console.WriteLine($"{Unsafe.SizeOf<Stamp<T>>()} {Unsafe.ByteOffset(ref values[0], ref values[1])} " +
            $"{RuntimeHelpers.IsReferenceOrContainsReferences<Stamp<T>>()} {default(Stamp<T>).Add(4)}");
    }

    static void Main()
    {
        Check<int>();
        Check<object>();
        Check<Stamp<string>>();
        Console.WriteLine($"container {Unsafe.SizeOf<Container>()}");
        foreach (var x in new[] { 0, 1, -1, int.MaxValue, int.MinValue })
            Console.WriteLine($"{x} {Cases.Probe(x)}");
    }
}
