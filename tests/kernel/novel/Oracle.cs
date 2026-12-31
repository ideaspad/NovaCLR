using System;
using System.Runtime.InteropServices;
using Unrelated;

internal static class Oracle
{
    private static void Observe(Func<int, int> method, int x, int expected)
    {
        int observed = method(x);
        Console.WriteLine(FormattableString.Invariant($"{method.Method.Name},{x},{observed}"));
        if (observed != expected) throw new InvalidOperationException(method.Method.Name);
    }

    private static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14)
            || !OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected Windows x64 .NET 10.0.14");
        Console.WriteLine("method,input,result");
        Observe(Exercises.Spacing, 8, 91);
        Observe(Exercises.Spacing, -3, -30);
        Observe(Exercises.Nested, 12, 31);
        Observe(Exercises.Nested, -3, 1);
        Observe(Exercises.Snapshot, 8, 61);
        Observe(Exercises.Snapshot, -3, 50);
        Observe(Exercises.Alternate, 6, 2333);
        Observe(Exercises.Alternate, -3, 1334);
        Observe(Exercises.Search, 3, 17);
        Observe(Exercises.Search, int.MaxValue, 123);
        Observe(Exercises.Search, -2, 12);
        Observe(Exercises.Range, 8, 30);
        Observe(Exercises.Range, -3, 19);
        Observe(Exercises.Walk, 4, 272);
        Observe(Exercises.Walk, -3, 202);
    }
}
