using System;
using System.Runtime.InteropServices;
using Nova.Tests;

internal static class Reference
{
    private static int Main()
    {
        if (Environment.Version != new Version(10, 0, 14)
            || !OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected Windows x64 .NET 10.0.14");

        // The reference runner is separate from the DLL submitted to NovaCLR.
        (Func<int, int> Run, int Input, int Expected)[] cases =
        [
            (KernelCases.Clamp, -1, 0),
            (KernelCases.Clamp, 4, 4),
            (KernelCases.Clamp, 11, 10),
            (KernelCases.Wrap, int.MaxValue, int.MinValue),
            (KernelCases.Statics, 0, 112),
            (KernelCases.Statics, 0, 324),
            (KernelCases.Interior, 37, 37),
            (KernelCases.Fill, 41, 42),
            (KernelCases.Dispatch, 7, 8),
            (KernelCases.Unwind, 1, 13),
            (KernelCases.Unwind, int.MaxValue, 51)
        ];
        Console.WriteLine("sequence,method,input,result");
        int sequence = 0;
        foreach (var test in cases)
        {
            int actual = test.Run(test.Input);
            Console.WriteLine(FormattableString.Invariant(
                $"{++sequence},{test.Run.Method.Name},{test.Input},{actual}"));
            if (test.Expected != actual) return 1;
        }
        return 0;
    }
}
