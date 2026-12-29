using System;
using System.Globalization;
using System.IO;
using System.Reflection.Emit;
using static System.Reflection.Emit.OpCodes;

if (Environment.Version.Major != 10) throw new InvalidOperationException("Requires .NET 10");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;

// Generate real CLI branches so that the CLR decides both signedness and direction.
static Func<int, int, int> Compile(OpCode op, bool binary)
{
    var method = new DynamicMethod(op.Name, typeof(int), [typeof(int), typeof(int)]);
    ILGenerator il = method.GetILGenerator();
    il.Emit(Ldarg_0);
    if (binary) il.Emit(Ldarg_1);
    if (op.FlowControl == FlowControl.Cond_Branch)
    {
        Label taken = il.DefineLabel();
        il.Emit(op, taken);
        il.Emit(Ldc_I4_0);
        il.Emit(Ret);
        il.MarkLabel(taken);
        il.Emit(Ldc_I4_1);
    }
    else
    {
        il.Emit(op);
    }
    il.Emit(Ret);
    return method.CreateDelegate<Func<int, int, int>>();
}

OpCode[] unary = [
    Brfalse, Brfalse_S, Brtrue, Brtrue_S, Neg, Not, Conv_I1, Conv_I2, Conv_I4, Conv_U4,
    Conv_U1, Conv_U2, Conv_Ovf_I1_Un, Conv_Ovf_I2_Un, Conv_Ovf_I4_Un,
    Conv_Ovf_U1_Un, Conv_Ovf_U2_Un, Conv_Ovf_U4_Un,
    Conv_Ovf_I1, Conv_Ovf_U1, Conv_Ovf_I2, Conv_Ovf_U2, Conv_Ovf_I4, Conv_Ovf_U4
];
OpCode[] binary = [
    Add, Sub, Mul, Div, Div_Un, Rem, Rem_Un, And, Or, Xor, Shl, Shr, Shr_Un,
    Add_Ovf, Add_Ovf_Un, Mul_Ovf, Mul_Ovf_Un, Sub_Ovf, Sub_Ovf_Un,
    Ceq, Cgt, Cgt_Un, Clt, Clt_Un,
    Beq, Bge, Bgt, Ble, Blt, Bne_Un, Bge_Un, Bgt_Un, Ble_Un, Blt_Un,
    Beq_S, Bge_S, Bgt_S, Ble_S, Blt_S, Bne_Un_S, Bge_Un_S, Bgt_Un_S, Ble_Un_S, Blt_Un_S
];
int[] inputs = [
    int.MinValue, int.MinValue + 1, -65536, -46341, -32769, -32768, -129, -128,
    -33, -32, -31, -2, -1, 0, 1, 2, 30, 31, 32, 33, 127, 128, 255, 256, 32767,
    32768, 46340, 46341, 65535, 65536, 0x55555555, int.MaxValue
];
using var output = new StreamWriter(args[0]);
foreach (var (arity, codes) in new[] { (1, unary), (2, binary) })
{
    foreach (OpCode op in codes)
    {
        var run = Compile(op, arity == 2);
        foreach (int x in inputs)
        foreach (int y in arity == 2 ? inputs : new[] { 0 })
        {
            string expected;
            try { expected = run(x, y).ToString(); }
            catch (OverflowException e) { expected = e.GetType().FullName; }
            catch (DivideByZeroException e) { expected = e.GetType().FullName; }
            output.WriteLine($"{arity} {unchecked((ushort)op.Value)} {x} {y} {expected}");
        }
    }
}
Console.WriteLine($".NET {Environment.Version} {unary.Length} unary {binary.Length} binary");
