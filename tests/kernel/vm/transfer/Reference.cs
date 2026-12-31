using System;
using System.Runtime.InteropServices;
using Unrelated;

internal static class Reference
{
    private static void Observe(Func<int, int> method, int input, int expected)
    {
        int actual = method(input);
        if (actual != expected)
            throw new InvalidOperationException(method.Method.Name);
        Console.WriteLine(FormattableString.Invariant($"{method.Method.Name},{input},{actual}"));
    }

    private static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14) ||
            !OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected Windows x64 .NET 10.0.14");
        Console.WriteLine("method,input,result");
#if ASSIGNMENT
        Observe(Transfer.Up, 37, 40);
        Observe(Transfer.Up, -5, -2);
        Observe(Transfer.Down, 37, 37);
        Observe(Transfer.Down, -5, -5);
        Observe(Transfer.DownAligned, 37, 46);
        Observe(Transfer.DownAligned, -5, 4);
        Observe(Transfer.Partial, 37, 41);
        Observe(Transfer.Partial, -5, -1);
        Observe(Transfer.InterfaceCast, 37, 37);
        Observe(Transfer.InterfaceCast, -5, -5);
        Observe(Transfer.ResizeReference, 37, 60);
        Observe(Transfer.ResizeReference, -5, 18);
        Observe(Transfer.ResizeNested, 37, 66);
        Observe(Transfer.ResizeNested, -5, 24);
        Observe(Transfer.Mismatch, 37, 37);
        Observe(Transfer.Mismatch, -5, -5);
        Observe(Transfer.Reliable, 37, 37);
        Observe(Transfer.Reliable, -5, -5);
        Observe(Transfer.GrowNested, 37, 55);
        Observe(Transfer.GrowNested, -5, 13);
#else
        Observe(Transfer.CopyReference, 37, 44);
        Observe(Transfer.CopyReference, -5, 2);
        Observe(Transfer.CopyData, 37, 51);
        Observe(Transfer.CopyData, -5, 9);
        Observe(Transfer.Grow, 37, 83);
        Observe(Transfer.Grow, -5, -1);
#endif
    }
}
