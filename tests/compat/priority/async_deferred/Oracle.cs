using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;

static class Oracle
{
    static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };

    static void Row(Func<int, int> run)
    {
        Console.Write("Deferred\t" + run.Method.Name);
        foreach (int x in Inputs) Console.Write("\t" + run(x));
        Console.WriteLine();
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        foreach (var publish in new Func<int, int>[] { Deferred.Publish, Deferred.Cancel, Deferred.Fail, Deferred.Zero })
        {
            Row(Deferred.Begin);
            Row(Deferred.Collect);
            Row(Deferred.Poll);
            Row(publish);
            Row(Deferred.Collect);
            Row(Deferred.Poll);
            Row(Deferred.Retry);
            Row(Deferred.ReadTask);
            Row(Deferred.ReadValue);
            Row(Deferred.Release);
        }

        Row(Deferred.StartChain);
        Row(Deferred.Advance);
        Row(Deferred.InspectChain);
        Row(Deferred.Release);
        Row(Deferred.Begin);
        Row(Deferred.Direct);
        Row(Deferred.FinishOnly);
        Row(Deferred.Poll);
        Row(Deferred.FinishOther);
        Row(Deferred.ReadTask);
        Row(Deferred.Direct);
        Row(Deferred.Release);
        Row(Deferred.Control);
        const BindingFlags declared = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance |
                                      BindingFlags.Static | BindingFlags.DeclaredOnly;
        var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
            .Where(field => field.FieldType == typeof(OpCode))
            .Select(field => (OpCode)field.GetValue(null)!)
            .ToDictionary(code => unchecked((ushort)code.Value));

        using var methods = new StreamWriter("methods.tsv");
        using var sites = new StreamWriter("sites.tsv");
        using var fields = new StreamWriter("fields.tsv");
        var module = typeof(Deferred).Module;
        foreach (var type in module.GetTypes().Where(t => t == typeof(Deferred) ||
                                                          t.DeclaringType == typeof(Deferred)))
        {
            foreach (var field in type.GetFields(declared))
            {
                string signature = Convert.ToHexString(module.ResolveSignature(field.MetadataToken));
                fields.WriteLine($"{field.MetadataToken:X8}\t{type.FullName}\t{field.Name}\t" +
                                 $"{(int)field.Attributes:X4}\t{signature}");
            }
            foreach (var method in type.GetMethods(declared).Cast<MethodBase>().Concat(type.GetConstructors(declared)))
            {
                var il = method.GetMethodBody()!.GetILAsByteArray()!;
                methods.WriteLine($"{method.MetadataToken:X8}\t{type.FullName}::{method.Name}\t" +
                                  $"{Convert.ToHexString(module.ResolveSignature(method.MetadataToken))}\t" +
                                  Convert.ToHexString(il));
                for (int next = 0; next < il.Length;)
                {
                    int offset = next;
                    ushort op = il[next++];
                    if (op == 0xfe) op = (ushort)(0xfe00 | il[next++]);
                    var code = codes[op];
                    if (code.OperandType is OperandType.InlineMethod or OperandType.InlineField)
                    {
                        int token = BitConverter.ToInt32(il, next);
                        var target = module.ResolveMember(token)!;
                        sites.WriteLine($"{method.MetadataToken:X8}\tIL_{offset:X4}\t{code.Value:X}\t{token:X8}\t" +
                                        $"{target.DeclaringType!.FullName!.Split('[')[0]}::{target.Name}");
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
    }
}
