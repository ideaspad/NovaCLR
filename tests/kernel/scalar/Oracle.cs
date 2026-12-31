using System;
using System.Runtime.InteropServices;
using Nova.Scalar;
using Nova.Tests;

internal static class Oracle
{
    private static void Check(string name, int observed, int expected)
    {
        Console.WriteLine(FormattableString.Invariant($"{name},{observed}"));
        if (observed != expected) throw new InvalidOperationException(name);
    }

    private static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14)
            || !OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected .NET 10.0.14 on Windows x64");

        Console.WriteLine("case,result");
        Check("one-negative", KernelCases.Clamp(-1), 0);
        Check("two-negative", Probe.Clamp(-1, 6), 0);
        Check("one-middle", KernelCases.Clamp(4), 4);
        Check("two-middle", Probe.Clamp(5, 6), 5);
        Check("one-high", KernelCases.Clamp(11), 10);
        Check("two-high", Probe.Clamp(11, 6), 6);
        Check("wrap", KernelCases.Wrap(int.MaxValue), int.MinValue);
        Check("zero", Choices.Map(), 91);
        Check("signed", Choices.Map(8), 5);
        Check("pair", Choices.Map(8, 4), 84);
        Check("merge-a", Choices.Merge(-4), 1004);
        Check("merge-b", Choices.Merge(4), 1005);
        Check("swap-even", Choices.Swap(4), 37);
        Check("swap-odd", Choices.Swap(5), 73);
        Check("swap-near-limit", Choices.Swap(90907), 73);
    }
}
