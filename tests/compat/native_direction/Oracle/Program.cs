using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var cases = File.CreateText("cases.tsv");
using var il = File.CreateText("il.tsv");
foreach (var method in typeof(NativeDirection).GetMethods(
    BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly | BindingFlags.Static))
{
    var body = method.GetMethodBody()!;
    var parameters = method.GetParameters();
    foreach (var parameter in parameters.Where(p => p.ParameterType.IsByRef))
    {
        int markers = parameter.CustomAttributes.Count(a => a.AttributeType == typeof(IsReadOnlyAttribute));
        if (markers != (parameter.IsIn ? 1 : 0))
            throw new InvalidOperationException($"Unexpected readonly marker on {method} argument {parameter.Position}");
    }
    var flags = string.Join(',', parameters.Select(p => p.Attributes));
    il.WriteLine($"{method.MetadataToken:X8}\t{method}\t{Convert.ToHexString(body.GetILAsByteArray()!)}\t{body.InitLocals}\t{flags}");
    if (!method.IsPublic)
        continue;
    var invoke = method.CreateDelegate<Func<int, int>>();
    cases.WriteLine($"NativeDirection\t{method.Name}\t{string.Join('\t', inputs.Select(invoke))}");
}
Console.WriteLine($".NET {Environment.Version} width={IntPtr.Size * 8}");
