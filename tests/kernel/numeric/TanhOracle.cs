using System;
using System.Reflection;
using System.Runtime.InteropServices;

// Independent oracle for the raw service tests, never linked to the runtime.
internal static class TanhOracle
{
    private static void Main()
    {
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Need .NET 10.0.14 win-x64");
        var method = typeof(Math).GetMethod(nameof(Math.Tanh), new[] { typeof(double) });
        if (method.GetMethodBody() != null || method.GetMethodImplementationFlags() != MethodImplAttributes.InternalCall ||
            Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken)) != "00010D0D")
            throw new InvalidOperationException("Unexpected Tanh declaration");
        Console.Error.WriteLine($"{method.Module.ModuleVersionId} {method.MetadataToken:x8} " +
            $"{(int)method.Attributes:x} {(int)method.GetMethodImplementationFlags():x}");
        foreach (ulong input in new ulong[] {
            0, 1, 0x000fffffffffffff, 0x0010000000000000,
            0x3c90000000000000, 0x3e40000000000000, 0x3fb999999999999a,
            0x3fd0000000000000, 0x3fefffffffffffff, 0x3ff0000000000000,
            0x3ff0000000000001, 0x4000000000000000, 0x4033000000000000,
            0x4034000000000000, 0x7fefffffffffffff, 0x7ff0000000000000,
            0x7ff0000000000001, 0x7ff8000012345678
        })
        {
            foreach (ulong bits in new[] { input, input | (1UL << 63) })
            {
                double result = Math.Tanh(BitConverter.UInt64BitsToDouble(bits));
                Console.WriteLine($"{bits:x16} {BitConverter.DoubleToUInt64Bits(result):x16}");
            }
        }
    }
}
