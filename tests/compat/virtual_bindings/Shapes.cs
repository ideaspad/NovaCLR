extern alias Twin;

using System;
using System.Collections.Generic;
using System.Reflection;
using System.Reflection.Emit;
using Remote;
using Other = Twin::Remote.Kernel;

// Run only under the reference runtime. Decode real IL instruction boundaries
// so that a byte in a token, constant or branch cannot be mistaken for a call.
static class Shapes
{
    private static readonly Dictionary<short, OpCode> Ops = new();

    private static int Width(OperandType type) => type switch
    {
        OperandType.InlineNone => 0,
        OperandType.ShortInlineI or OperandType.ShortInlineVar or OperandType.ShortInlineBrTarget => 1,
        OperandType.InlineVar => 2,
        OperandType.InlineI8 or OperandType.InlineR => 8,
        OperandType.InlineSwitch => throw new InvalidOperationException("unexpected switch"),
        _ => 4
    };

    private static void Show(Type type, string name)
    {
        var method = type.GetMethod(name)!;
        byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
        Console.WriteLine($"BODY {name} {Convert.ToHexString(il)}");
        for (int pc = 0; pc < il.Length;)
        {
            int start = pc;
            short code = il[pc++];
            if (code == 0xfe) code = unchecked((short)(0xfe00 | il[pc++]));
            OpCode op = Ops[code];
            if (op.OperandType == OperandType.InlineMethod)
            {
                int token = BitConverter.ToInt32(il, pc);
                var target = method.Module.ResolveMethod(token)!;
                var owner = target.DeclaringType;
                if (owner == typeof(Kernel) || owner == typeof(Other) || owner == typeof(Shadow) ||
                    owner == typeof(TaskBase))
                {
                    string image = owner.Assembly.GetName().Name!;
                    Console.WriteLine($"SITE {name} {start} {op.Name} {token:X8} {image} {owner.Name}.{target.Name}");
                }
            }
            pc += Width(op.OperandType);
        }
    }

    public static void Show()
    {
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Static | BindingFlags.Public))
        {
            var op = (OpCode)field.GetValue(null)!;
            Ops[op.Value] = op;
        }
        foreach (string name in new[] { "StartDirect", "StartAddress", "StartVirtual", "DirectAddress",
                                       "StartDirectAddress", "StartAddressVirtual", "StartVirtualDirect",
                                       "DirectOnly" })
            Show(typeof(Local), name);
        foreach (string name in new[] { "RebindAfterCall", "RebindAfterAddress", "Hidden", "Alias",
                                       "RebindHidden", "TwinOnly",
                                       "AbstractFirst", "AbstractLast", "NullRecovery", "RestoreAfterCall" })
            Show(typeof(DispatchOrder), name);
        var parentMethod = typeof(Local).GetMethod("Score", [typeof(int)])!;
        var childMethod = typeof(Child).GetMethod("Score", [typeof(int)])!;
        Console.WriteLine($"LOCAL {parentMethod.MetadataToken:X8} {childMethod.MetadataToken:X8}");
        var change = typeof(TaskBase).GetMethod("Change")!;
        if (!change.IsAbstract || change.GetMethodBody() != null ||
            typeof(Split).GetMethod("Score", [typeof(int)])!.GetBaseDefinition()!.DeclaringType != typeof(Shadow))
            throw new InvalidOperationException("unexpected slot declaration");
        var root = typeof(Kernel).GetMethod("Score", [typeof(int)])!;
        var twin = typeof(Other).GetMethod("Score", [typeof(int)])!;
        if (root.MetadataToken != twin.MetadataToken || root.Module == twin.Module ||
            parentMethod.GetBaseDefinition() != root || childMethod.GetBaseDefinition() != root ||
            typeof(SubTask).GetMethod("Change")!.GetBaseDefinition() != typeof(TaskBase).GetMethod("Change"))
            throw new InvalidOperationException("slot identity changed");
    }
}
