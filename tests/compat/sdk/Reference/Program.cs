using System;
using System.Collections.Generic;
using System.Globalization;
using System.Reflection;
using System.Reflection.Emit;

public static class Program
{
    // Walk instruction boundaries. A matching byte in a token or branch operand
    // must not be accepted as evidence of a switch or a checked opcode.
    private static Dictionary<OpCode, int> Locations(MethodInfo method)
    {
        var ops = new Dictionary<int, OpCode>();
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            if (field.GetValue(null) is OpCode code && code.Size == 1)
                ops[code.Value] = code;
        }
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        var offsets = new Dictionary<OpCode, int>();
        int next = 0;
        while (next < il.Length)
        {
            int start = next;
            OpCode op = ops[il[next++]];
            if (op == OpCodes.Call)
            {
                var target = method.Module.ResolveMethod(BitConverter.ToInt32(il, next));
                if (target != typeof(Math).GetMethod("Clamp", [typeof(int), typeof(int), typeof(int)]))
                    throw new InvalidOperationException("Expected Math.Clamp(Int32, Int32, Int32)");
            }
            if (op == OpCodes.Call || op == OpCodes.Switch || op == OpCodes.Add_Ovf ||
                op == OpCodes.Sub_Ovf || op == OpCodes.Mul_Ovf)
                offsets.Add(op, start);
            next += op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or
                    OperandType.ShortInlineVar => 1,
                OperandType.InlineMethod or OperandType.InlineI or OperandType.InlineBrTarget => 4,
                OperandType.InlineSwitch => 4 + 4 * BitConverter.ToInt32(il, next),
                _ => throw new InvalidOperationException("Unexpected Stock IL shape"),
            };
        }
        if (next != il.Length || offsets.Count != 5)
            throw new InvalidOperationException("Missing Stock instruction");
        return offsets;
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var method = typeof(Inventory).GetMethod(nameof(Inventory.Adjust));
        var positions = Locations(method);
        Console.WriteLine($"{method.MetadataToken} {positions[OpCodes.Switch]}");
        (int, int, int, int)[] rows =
        [
            (0, 6, 7, 18), (0, 17, 8, 18), (1, 7, 2, 18), (1, 3, 7, 18),
            (2, 0, 3, 100), (3, 0, -1, 100), (4, 12, 3, 100), (5, 0, 3, 100),
            (-1, 17, 0, 18), (6, 7, 0, 0), (int.MaxValue, int.MaxValue, 0, int.MaxValue),
            (0, int.MaxValue, 1, 5), (1, int.MinValue, 1, 5), (2, 0, int.MaxValue, 5),
            (0, 10, 5, -1), (0, int.MaxValue, 1, -1),
        ];
        foreach (var (operation, stock, units, capacity) in rows)
        {
            string input = $"{operation} {stock} {units} {capacity}";
            try
            {
                int result = Inventory.Adjust(operation, stock, units, capacity);
                Console.WriteLine($"{input} {result} 0 -1");
            }
            catch (OverflowException)
            {
                OpCode op = operation switch
                {
                    0 => OpCodes.Add_Ovf,
                    1 => OpCodes.Sub_Ovf,
                    2 => OpCodes.Mul_Ovf,
                    _ => throw new InvalidOperationException("Unexpected overflow"),
                };
                Console.WriteLine($"{input} 0 1 {positions[op]}");
            }
            catch (ArgumentException)
            {
                Console.WriteLine($"{input} 0 2 {positions[OpCodes.Call]}");
            }
        }
    }
}
