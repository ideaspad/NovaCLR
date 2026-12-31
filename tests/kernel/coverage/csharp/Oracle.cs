using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

// Standalone Microsoft .NET observation process, never linked to the ABI host.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.WriteLine(Environment.Version);
Type type = Assembly.LoadFrom(args[0]).GetType(args[1], throwOnError: true)!;
const BindingFlags flags = BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly;
foreach (var method in type.GetMethods(flags).OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var parameters = method.GetParameters();
    if (method.ReturnType != typeof(int) || parameters.Length != 1 ||
        parameters[0].ParameterType != typeof(int) || method.ContainsGenericParameters)
        continue;
    foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
    {
        string Observe()
        {
            try
            {
                return ((int)method.Invoke(null, new object[] { x })!).ToString();
            }
            catch (TargetInvocationException e)
            {
                return "throws:" + e.InnerException!.GetType().FullName;
            }
        }
        var value = Observe();
        if (value != Observe()) throw new InvalidOperationException("Unstable " + method.Name);
        Console.WriteLine($"{method.Name}\t{method.MetadataToken}\t{x}\t{value}");
    }
}
