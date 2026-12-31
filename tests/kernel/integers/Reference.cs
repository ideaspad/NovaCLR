using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;

internal static class Reference
{
    private static readonly int[] Inputs =
    {
        int.MinValue, int.MinValue + 1, -16777219, -65536, -32769, -32768, -32767,
        -259, -129, -128, -127, -42, -41, -40, -17, -4, -3, -2, -1, 0, 1, 2, 3, 4,
        17, 40, 41, 42, 126, 127, 128, 129, 254, 255, 256, 259, 32766, 32767, 32768,
        32769, 65534, 65535, 65536, 16777219, int.MaxValue - 1, int.MaxValue
    };

    private static void Main(string[] args)
    {
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected .NET 10.0.14 Windows x64");
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var type = Assembly.LoadFrom(Path.GetFullPath(args[0])).GetType(args[1], true);
        int request = 0, caught = 0;
        Exception observed = null;
        AppDomain.CurrentDomain.FirstChanceException += (_, e) =>
        {
            if (e.Exception is ArithmeticException or IndexOutOfRangeException)
            {
                observed = e.Exception;
                ++caught;
            }
        };
        using var events = new StreamWriter(args[2]);
        events.WriteLine("request,handlers,type,hresult");
        foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            var parameters = method.GetParameters();
            if (method.ReturnType != typeof(int) || parameters.Length != 1 || parameters[0].ParameterType != typeof(int))
                throw new InvalidOperationException(method.Name);
            foreach (int input in Inputs)
            {
                caught = 0;
                observed = null;
                int result = (int)method.Invoke(null, new object[] { input });
                events.WriteLine($"{++request},{caught},{observed?.GetType().FullName},{observed?.HResult:X8}");
                Console.WriteLine($"{method.Name},{input},{result}");
            }
        }
    }
}
