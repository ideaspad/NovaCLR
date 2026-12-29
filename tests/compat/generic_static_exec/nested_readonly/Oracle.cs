using System;

static class Oracle
{
    private static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };

    static void Test(Func<int, int> method, int x)
    {
        try { Console.WriteLine($"{method.Method.Name} {x} {method(x)} 0"); }
        catch (MissingFieldException) { Console.WriteLine($"{method.Method.Name} {x} 0 6"); }
        catch (TypeInitializationException) { Console.WriteLine($"{method.Method.Name} {x} 0 6"); }
    }

    static void Row(Func<int, int> method)
    {
        Console.Write($"Guest\t{method.Method.Name}");
        foreach (int x in Inputs) Console.Write($"\t{method(x)}");
        Console.WriteLine();
    }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "--tsv")
        {
            Row(Guest.Log);
            Row(Guest.LazyPing);
            Row(Guest.LazyCount);
            Row(Guest.LazyRead);
            Row(Guest.LazyCount);
            Row(Guest.LazyFailPing);
            Row(Guest.Cold);
            Row(Guest.Log);
            Row(Guest.Caught);
            Row(Guest.Log);
            Row(Guest.Total);
            Row(Guest.Identity);
            Row(Guest.Root);
            Row(Guest.Middle);
            Row(Guest.Alternate);
            Row(Guest.Log);
            Row(Guest.Local);
            Row(Guest.Log);
            Row(Guest.CachedChain);
            Row(Guest.FaultCounts);
            Row(Guest.SetDivisor);
            Row(Guest.CachedChain);
            Row(Guest.FaultCounts);
            Row(Guest.LazyFailPing);
            Row(Guest.Outer);
            return;
        }

        Test(Guest.Log, 0);
        Test(Guest.LazyPing, 10);
        Test(Guest.LazyCount, 0);
        Test(Guest.LazyRead, 5);
        Test(Guest.LazyCount, 0);
        Test(Guest.LazyRead, -2);
        Test(Guest.LazyCount, 0);
        Test(Guest.LazyFailPing, 4);
        Test(Guest.Cold, 11);
        Test(Guest.Log, 0);
        Test(Guest.Shared, 12);
        Test(Guest.Log, 0);
        Test(Guest.Level, 13);
        Test(Guest.Caught, 31);
        Test(Guest.Log, 0);
        Test(Guest.Mix, 14);
        Test(Guest.Log, 0);
        Test(Guest.Total, 15);
        Test(Guest.Identity, 16);
        Test(Guest.Root, 17);
        Test(Guest.Middle, 18);
        Test(Guest.Alternate, 19);
        Test(Guest.Log, 0);
        Test(Guest.Local, 20);
        Test(Guest.Log, 0);
        Test(Guest.Address, 21);
        Test(Guest.Mix, -1);
        Test(Guest.Shared, -2);
        Test(Guest.Level, -3);
        Test(Guest.Identity, -4);
        Test(Guest.Log, 0);
        Test(Guest.FaultCounts, 0);
        Test(Guest.FailEnd, 22);
        Test(Guest.FailLazy, 23);
        Test(Guest.FaultCounts, 0);
        Test(Guest.SetDivisor, 3);
        Test(Guest.FailEndSibling, 24);
        Test(Guest.FailLazySibling, 25);
        Test(Guest.LazyFailPing, 8);
        Test(Guest.CachedChain, 26);
        Test(Guest.FaultCounts, 0);
        Test(Guest.Outer, 0);
    }
}
