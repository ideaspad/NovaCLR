using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;

internal static class Oracle
{
    private static readonly int[] Inputs =
    {
        int.MinValue, -16777219, -32769, -259, -129, -17, -8, -7, -6, -5, -4, -3, -2, -1,
        0, 1, 2, 3, 4, 5, 6, 7, 8, 17, 129, 259, 32769, 16777219, int.MaxValue
    };

    private static void Main(string[] args)
    {
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected .NET 10.0.14 Windows x64");
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var type = Assembly.LoadFrom(Path.GetFullPath(args[0])).GetType(args[1], true);
        foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            if (method.ReturnType != typeof(int)) throw new InvalidOperationException(method.Name);
            var parameters = method.GetParameters();
            if (parameters.Length == 0)
            {
                var result = (int)method.Invoke(null, null);
                Console.WriteLine($"{method.Name},-,{result}");
                continue;
            }
            if (parameters.Length != 1 || parameters[0].ParameterType != typeof(int))
                throw new InvalidOperationException(method.Name);
            foreach (var x in Inputs)
                Console.WriteLine($"{method.Name},{x},{method.Invoke(null, new object[] { x })}");
        }
    }
}
