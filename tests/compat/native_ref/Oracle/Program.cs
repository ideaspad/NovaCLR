using System.Globalization;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var cases = File.CreateText("cases.tsv");
using var il = File.CreateText("il.tsv");
foreach (var method in typeof(NativeRef).GetMethods(
    BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly | BindingFlags.Static))
{
    il.WriteLine($"{method.MetadataToken:X8}\t{method}\t{Convert.ToHexString(method.GetMethodBody()!.GetILAsByteArray()!)}");
    if (!method.IsPublic)
        continue;
    var invoke = method.CreateDelegate<Func<int, int>>();
    cases.WriteLine($"NativeRef\t{method.Name}\t{string.Join('\t', inputs.Select(invoke))}");
}
Console.WriteLine($".NET {Environment.Version} width={IntPtr.Size * 8}");
