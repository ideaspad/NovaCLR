using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;

Console.WriteLine(Environment.Version);
var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Where(field => field.FieldType == typeof(OpCode))
    .Select(field => (OpCode)field.GetValue(null)!)
    .ToDictionary(code => unchecked((ushort)code.Value));
using var definitions = new StreamWriter("definitions.tsv");
using var calls = new StreamWriter("calls.tsv");
using var signatures = new StreamWriter("signatures.tsv");
foreach (var assembly in new[] { typeof(Client).Assembly, Assembly.Load("East"), Assembly.Load("West") })
{
    var image = assembly.GetName().Name;
    const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance |
                               BindingFlags.Static | BindingFlags.DeclaredOnly;
    foreach (var type in assembly.GetTypes())
    foreach (var method in type.GetMethods(flags).Cast<MethodBase>().Concat(type.GetConstructors(flags)))
    {
        var body = method.GetMethodBody()!;
        var il = body.GetILAsByteArray()!;
        signatures.WriteLine($"{image}\t{method.MetadataToken:X8}\t" +
                             Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken)));
        var locals = string.Join(",", body.LocalVariables.Select(slot => slot.LocalType.Name));
        definitions.WriteLine($"{image}\t{method.MetadataToken:X8}\t{type.FullName}::{method.Name}\t" +
                              $"{Convert.ToHexString(il)}\t{locals}");
        for (int next = 0; next < il.Length;)
        {
            int offset = next;
            ushort op = il[next++];
            if (op == 0xfe) op = (ushort)(0xfe00 | il[next++]);
            var code = codes[op];
            if (code.OperandType == OperandType.InlineMethod)
            {
                int token = BitConverter.ToInt32(il, next);
                var target = method.Module.ResolveMethod(token)!;
                calls.WriteLine($"{image}\t{method.MetadataToken:X8}\tIL_{offset:X4}\t{token:X8}\t" +
                                $"{code.Name}\t{target.Module.Assembly.GetName().Name}\t" +
                                $"{target.MetadataToken:X8}\t{target.DeclaringType!.Name}::{target.Name}");
            }
            next += code.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => 4 + 4 * BitConverter.ToInt32(il, next),
                _ => 4
            };
        }
    }
}
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var output = new StreamWriter("cases.tsv");
foreach (var name in typeof(Client).GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)
             .OrderBy(method => method.MetadataToken).Select(method => method.Name))
{
    var invoke = typeof(Client).GetMethod(name)!.CreateDelegate<Func<int, int>>();
    output.WriteLine($"Client\t{name}\t" + string.Join("\t", inputs.Select(invoke)));
}
