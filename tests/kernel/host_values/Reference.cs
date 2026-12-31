using System;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
using static Independent.Values;

internal static class Reference
{
    private static void Main()
    {
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected .NET 10.0.14 Windows x64");
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine($"Map,{typeof(Independent.Values).GetMethod("Map").MetadataToken:X8}");
        var cell = Make(37);
        var alias = Echo(cell);
        Console.WriteLine($"Read,{Read(cell)}");
        Console.WriteLine($"Same,{Same(cell, alias)}");
        Console.WriteLine($"Update,{Update(alias, 5)}");
        Console.WriteLine($"After,{Read(cell)}");
        Console.WriteLine($"Empty,{Read(Echo(null))}");
        Console.WriteLine($"Apply,{Apply(11)}");
        Console.WriteLine($"Twice,{Twice(11)}");
        Console.WriteLine($"Long,{Long(0x123456789abcdeL, -17)}");
        Console.WriteLine($"Single,{BitConverter.SingleToUInt32Bits(Single(-0.0f)):X8}");
        Console.WriteLine($"Double,{BitConverter.DoubleToUInt64Bits(Double(BitConverter.UInt64BitsToDouble(0x7ff80000000000c5UL))):X16}");
        Console.WriteLine($"Mix,{BitConverter.DoubleToUInt64Bits(Mix(1.25f, 7, -2.0, -3, alias)):X16}");
        try { Raise(1); throw new InvalidOperationException("Missing exception"); }
        catch (NullReferenceException error) { Console.WriteLine($"Inspect,{Inspect(error)}"); }
        Console.WriteLine($"Recovered,{Raise(0)}");
    }
}
