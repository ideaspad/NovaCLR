using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;

internal static class Reference
{
    private static void Main(string[] args)
    {
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected .NET 10.0.14 Windows x64");
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var type = Assembly.LoadFrom(Path.GetFullPath(args[0])).GetType(args[1], true);
        foreach (var name in args[2..])
        {
            var method = type.GetMethod(name, BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly);
            if (method == null || method.ReturnType != typeof(int)) throw new InvalidOperationException(name);
            foreach (int input in new[] { 41, -7, 0, int.MinValue, int.MaxValue })
            {
                int result = (int)method.Invoke(null, new object[] { input });
                Console.WriteLine($"{name},{input},{result}");
            }
        }
    }
}
