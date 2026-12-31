using System;
using System.Runtime.InteropServices;
using Nova.Tests;
using Sample;

internal static class Oracle
{
    private static void Check(string name, int value, int expected)
    {
        Console.WriteLine(FormattableString.Invariant($"{name},{value}"));
        if (value != expected) throw new InvalidOperationException(name);
    }

    private static void Main(string[] args)
    {
        if (Environment.Version != new Version(10, 0, 14)
            || !OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected .NET 10.0.14 on Windows x64");
        if (args.Length == 1 && args[0] == "fresh")
        {
            Check("fresh", KernelCases.Statics(0), 112);
            Check("fresh-starts", Calls.Initialized(0), 0);
            return;
        }
        // A wrong provider must not silently pass by returning the same value.
        int delta = args[0] switch
        {
            "direct" => 0,
            "forwarded" => -1,
            "back" => 2,
            _ => throw new ArgumentException("Unknown binding route")
        };
        Console.WriteLine("case,result");
        Check("statics", KernelCases.Statics(0), 112);
        Check("other-generics", Calls.Isolated(0), 13);
        Check("same-token-1", KernelCases.Clamp(19), 10);
        Check("same-token-2", Probe.Clamp(19, 8), 8);
        Check("same-token-3", Calls.Offset(19), 24);
        Check("same-token-4", Upstream.Counter.Scale(19), 56 + delta);
        Check("nested", Calls.Twice(5), 15);
        Check("recursive", Calls.Sum(9), 45);
        Check("cross-assembly", Calls.Remote(7), 22 + delta);
        Check("before-cctor", Calls.Initialized(0), 0);
        Check("first-cctor", Calls.Initialized(1), 142);
        Check("repeat-cctor", Calls.Initialized(1), 142);
        Check("statics-next", KernelCases.Statics(0), 324);
        Check("other-generics-next", Calls.Isolated(0), 36);
        Check("write-then-call", Calls.Pending(7), 22 + delta);
        Check("writes", Calls.Writes(0), 1);
    }
}
