using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] values = [
    int.MinValue, int.MinValue + 1, -65537, -32769, -32768, -129, -128, -33, -1,
    0, 1, 2, 3, 4, 5, 6, 7, 8, 31, 32, 33, 127, 128, 255, 256, 32767, 32768,
    65535, 65536, int.MaxValue - 1, int.MaxValue
];
using var output = new StreamWriter(args[0], false, new UTF8Encoding(false));
using var selected = new StreamWriter(args[1], false, new UTF8Encoding(false));
int cases = 0;
foreach (var type in new[] { typeof(IntegerCases), typeof(IntrinsicProbe) })
{
    foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
    {
        int count = method.GetParameters().Length;
        if (method.ReturnType != typeof(int) || count < 1 || count > 3)
        {
            throw new InvalidDataException(method.Name);
        }
        // Keep all wrappers in the DLL and oracle. Only select single-image methods for AOT.
        bool external = type == typeof(IntrinsicProbe) && method.Name is
            "MathAbs" or "MathSign" or "MathMax" or "MathMin" or "MathClamp" or
            "IntMin" or "IntMax" or "IntClamp" or "IntAbs" or "IntSign" or "IntCopySign" or "IntIsPow2";
        if (!external) selected.WriteLine(method.MetadataToken.ToString("X8"));
        foreach (int x in values)
        foreach (int y in count >= 2 ? values : new[] { 0 })
        foreach (int z in count == 3 ? new[] { int.MinValue, 0, int.MaxValue } : new[] { 0 })
        {
            object[] parameters = new object[] { x, y, z }[..count];
            string exception = "-";
            int result = 0;
            try
            {
                result = (int)method.Invoke(null, parameters);
            }
            catch (TargetInvocationException error) when (error.InnerException is OverflowException or ArgumentException)
            {
                exception = error.InnerException.GetType().FullName;
            }
            output.WriteLine($"{type.Name} {method.Name} {count} {x} {y} {z} {result} {exception}");
            ++cases;
        }
    }
}
var bytes = File.ReadAllBytes(typeof(IntegerCases).Assembly.Location);
Console.WriteLine($".NET {Environment.Version} oracle: {cases} rows, DLL SHA256 {Convert.ToHexString(SHA256.HashData(bytes))}");
