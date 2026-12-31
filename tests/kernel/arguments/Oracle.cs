using System;
using System.Reflection;
using System.Runtime.InteropServices;
using Shipping;

internal static class Oracle
{
    private static void Check(Func<int, int> fn, int input, int expected)
    {
        int actual = fn(input);
        string name = $"{fn.Method.DeclaringType.FullName}::{fn.Method.Name}";
        if (actual != expected || fn(input) != actual)
            throw new InvalidOperationException($"{name}({input}) yielded {actual}, expected {expected}");
        Console.WriteLine(FormattableString.Invariant($"{name},{input},{actual}"));
    }

    private static void Adjustment(int units, int cartons, int loose)
    {
        int packed = cartons * 100 + loose;
        Check(Ledger.Initialized, units, packed);
        Check(Ledger.Seeded, units, packed);
        Check(Ledger.First, units, units);
        Check(Ledger.Last, units, units);
        Check(Ledger.Direct, units, packed);
        Check(Ledger.Reversed, units, packed);
        Check(Ledger.Joined, units, packed);
        Check(Ledger.Wrapped, units, packed);
        Check(Ledger.Generic, units, packed);
        Check(Ledger.Alias, units, cartons);
        Check(Ledger.AliasReversed, units, loose);
    }

    private static void Interruption(int step, int caught, int afterFinally, int filterAndCatch)
    {
        Check(Ledger.Interrupted, step, caught);
        Check(Ledger.Cleanup, step, afterFinally);
        Check(Ledger.Filter, step, filterAndCatch);
    }

    private static void Stock(int step, int fresh, int previous, int conditional,
                              int distinct, int shared, int alwaysThrows)
    {
        Check(Inventory.Fresh, step, fresh);
        Check(Inventory.Previous, step, previous);
        Check(Inventory.Conditional, step, conditional);
        Check(Inventory.Distinct, step, distinct);
        Check(Inventory.Shared, step, shared);
        Check(Inventory.AlwaysThrows, step, alwaysThrows);
    }

    private static void Inspect(Type type)
    {
        foreach (MethodInfo fn in type.GetMethods(
            BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            MethodBody body = fn.GetMethodBody();
            string il = Convert.ToHexString(body.GetILAsByteArray());
            Console.Error.WriteLine($"{fn.MetadataToken:X8},{type.FullName}::{fn.Name}," +
                $"{body.InitLocals},{body.LocalVariables.Count},{body.ExceptionHandlingClauses.Count},{il}");
        }
    }

    private static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14)
            || !OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected Windows x64 .NET 10.0.14");
        Console.Error.WriteLine("token,entry,initlocals,locals,handlers,il");
        Inspect(typeof(Ledger));
        Inspect(typeof(Inventory));
        Console.WriteLine("entry,argument,expected");
        Adjustment(-15, -3, 6);
        Adjustment(-7, -1, 0);
        Adjustment(0, 0, 0);
        Adjustment(23, 3, 2);
        Interruption(-1, 11719, 11711, 191711);
        Interruption(0, 10319, 10311, 190311);
        Interruption(1, 10305, 10311, 50311);
        Interruption(2, 305, 311, 311);
        Stock(-1, 1000, 8089, 439, 452, 429, 503);
        Stock(0, 1003, 3339, 479, 463, 439, 507);
        Stock(1, 336, 336, 479, 474, 449, 507);
        Stock(2, 337, 337, 479, 485, 459, 507);
    }
}
