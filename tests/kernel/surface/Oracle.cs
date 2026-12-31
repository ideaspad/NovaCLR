using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Text.Json;

internal static class Oracle
{
    private static readonly Dictionary<ushort, OpCode> Codes = typeof(OpCodes)
        .GetFields(BindingFlags.Public | BindingFlags.Static)
        .Where(f => f.FieldType == typeof(OpCode))
        .Select(f => (OpCode)f.GetValue(null))
        .ToDictionary(op => unchecked((ushort)op.Value));

    private static IEnumerable<object> Targets(MethodInfo method, byte[] bytes)
    {
        int position = 0;
        while (position < bytes.Length)
        {
            int il = position;
            ushort code = bytes[position++];
            if (code == 0xfe)
                code = (ushort)(0xfe00 | bytes[position++]);
            var op = Codes[code];
            int size = op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => checked(4 * (BitConverter.ToInt32(bytes, position) + 1)),
                _ => 4
            };
            if (size < 0 || size > bytes.Length - position)
                throw new InvalidDataException("Invalid instruction size");
            if (op == OpCodes.Call || op == OpCodes.Callvirt || op == OpCodes.Newobj)
            {
                var operand = BitConverter.ToInt32(bytes, position);
                var member = method.Module.ResolveMethod(operand);
                yield return new
                {
                    il, operand, op = op.Name, token = member.MetadataToken,
                    assembly = member.Module.Assembly.GetName().Name,
                    mvid = member.Module.ModuleVersionId,
                    owner = member.DeclaringType.ToString(),
                    signature = member.ToString()
                };
            }
            position += size;
        }
    }

    private static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
        if (Environment.Version.ToString() != "10.0.14" || !Environment.Is64BitProcess)
            throw new InvalidOperationException("Expected .NET 10.0.14 win-x64");
        var app = Assembly.LoadFrom(Path.GetFullPath("Surface.dll"));
        var type = app.GetType("Surface.Batch", true);
        using var sites = new StreamWriter("calls.jsonl");
        using var results = new StreamWriter("expected.tsv");
        var invoked = new HashSet<string>(StringComparer.Ordinal);
        foreach (string row in File.ReadLines("requests.tsv"))
        {
            var fields = row.Split('\t');
            var method = type.GetMethod(fields[0], BindingFlags.Public | BindingFlags.Static);
            if (method == null || fields.Length != 2 || method.ReturnType != typeof(int))
                throw new InvalidDataException("Invalid request");
            if (invoked.Add(method.Name))
            {
                var bytes = method.GetMethodBody().GetILAsByteArray();
                sites.WriteLine(JsonSerializer.Serialize(new
                {
                    method = method.Name, token = method.MetadataToken,
                    image = app.ManifestModule.ModuleVersionId, il = Convert.ToHexString(bytes),
                    calls = Targets(method, bytes)
                }));
            }
            int input = int.Parse(fields[1], CultureInfo.InvariantCulture);
            var result = method.CreateDelegate<Func<int, int>>()(input);
            results.WriteLine($"{method.Name}\t{input}\t{result}");
        }
        Console.WriteLine($"Reference wrappers={invoked.Count}, framework={Environment.Version}");
    }
}
