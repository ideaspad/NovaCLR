using System;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using Nova.Tests;

// Runs only in the independent Microsoft reference process. Method tokens,
// file digests, arities and answers are never read from the generated batch.
internal static class Oracle
{
    private static void Binding(Delegate target)
    {
        var method = target.Method;
        var bytes = File.ReadAllBytes(method.Module.Assembly.Location);
        Console.WriteLine($"{string.Join(' ', SHA256.HashData(bytes))} " +
                          $"{method.MetadataToken} {method.GetParameters().Length}");
    }

    private static void Case(int index, int a, int b, int result) =>
        Console.WriteLine($"{index} {unchecked((uint)a)} {unchecked((uint)b)} {unchecked((uint)result)}");

    private static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected .NET 10.0.14");
        Console.WriteLine(string.Join(' ', SHA256.HashData(Encoding.UTF8.GetBytes("win-x64/r1/i32/scalar-v1"))));
        Binding((Func<int, int>)KernelCases.Clamp);
        Binding((Func<int, int>)KernelCases.Wrap);
        Binding((Func<int, int, int>)Probe.Clamp);
        Binding((Func<int, int, int>)Variation.Hash);
        Binding((Func<int, int, int>)Variation.Mix);
        Binding((Func<int>)Variation.Zero);

        foreach (int value in new[] { int.MinValue, -1, 0, 4, 10, 11, int.MaxValue })
        {
            Case(1, value, 0, KernelCases.Clamp(value));
            Case(2, value, 0, KernelCases.Wrap(value));
            foreach (int n in new[] { -1, 0, 1, 6, 31, 32, 34 })
            {
                Case(3, value, n, Probe.Clamp(value, n));
                Case(4, value, n, Variation.Hash(value, n));
                Case(5, value, n, Variation.Mix(value, n));
            }
        }
        Case(6, 0, 0, Variation.Zero());
    }
}
