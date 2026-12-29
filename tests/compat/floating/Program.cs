using System;
using System.Globalization;
using System.IO;
using System.Reflection.Emit;
using static System.Reflection.Emit.OpCodes;

if (Environment.Version.Major != 10) throw new InvalidOperationException("Requires .NET 10");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
using var rows = new StreamWriter(args[0]);
int count = 0;

// Only load the operands needed by this IL instruction. Retain result bits by
// calling BitConverter directly in IL before crossing the managed call boundary.
static Func<T, T, ulong> Compile<T>(OpCode op, int arity, string target)
{
    var method = new DynamicMethod(op.Name, typeof(ulong), [typeof(T), typeof(T)]);
    var il = method.GetILGenerator();
    il.Emit(Ldarg_0);
    if (arity == 2) il.Emit(Ldarg_1);
    if (op.FlowControl == FlowControl.Cond_Branch)
    {
        Label taken = il.DefineLabel();
        il.Emit(op, taken);
        il.Emit(Ldc_I4_0);
        il.Emit(Conv_U8);
        il.Emit(Ret);
        il.MarkLabel(taken);
        il.Emit(Ldc_I4_1);
    }
    else
    {
        il.Emit(op);
    }
    if (target == "f32") il.Emit(Call, typeof(BitConverter).GetMethod(nameof(BitConverter.SingleToUInt32Bits)));
    if (target == "f64") il.Emit(Call, typeof(BitConverter).GetMethod(nameof(BitConverter.DoubleToUInt64Bits)));
    if (target == "f32" || target == "i32") il.Emit(Conv_U8);
    il.Emit(Ret);
    return method.CreateDelegate<Func<T, T, ulong>>();
}

void Probe<T>(string source, T[] values, Func<T, ulong> bits, bool floating)
{
    void Run(OpCode op, string target, int arity = 1)
    {
        var execute = Compile<T>(op, arity, target);
        foreach (T left in values)
        for (int i = 0; i < (arity == 2 ? values.Length : 1); ++i)
        {
            T right = values[i];
            string result;
            try { result = execute(left, right).ToString(); }
            catch (ArithmeticException e) { result = e.GetType().FullName; }
            rows.WriteLine($"{arity} {source} {unchecked((ushort)op.Value)} {target} {bits(left)} {bits(right)} {result}");
            ++count;
        }
    }
    Run(Conv_R4, "f32");
    Run(Conv_R8, "f64");
    if (!floating)
    {
        Run(Conv_R_Un, "f64");
        return;
    }
    Run(Neg, source);
    Run(Ckfinite, source);
    foreach (var op in new[] { Add, Sub, Mul, Div, Rem }) Run(op, source, 2);
    foreach (var op in new[] {
        Ceq, Clt, Clt_Un, Cgt, Cgt_Un, Beq, Bne_Un, Bge, Bge_Un, Bgt, Bgt_Un, Ble, Ble_Un, Blt, Blt_Un,
        Beq_S, Bne_Un_S, Bge_S, Bge_Un_S, Bgt_S, Bgt_Un_S, Ble_S, Ble_Un_S, Blt_S, Blt_Un_S
    }) Run(op, "i32", 2);
    foreach (var op in new[] {
        Conv_I1, Conv_U1, Conv_I2, Conv_U2, Conv_I4, Conv_U4,
        Conv_Ovf_I1, Conv_Ovf_U1, Conv_Ovf_I2, Conv_Ovf_U2, Conv_Ovf_I4, Conv_Ovf_U4
    }) Run(op, "i32");
    foreach (var op in new[] { Conv_I8, Conv_U8, Conv_Ovf_I8, Conv_Ovf_U8 }) Run(op, "i64");
}

double[] common = [
    0d, -0d, 1, -1, 0.5, -0.5, -0.999, 1.5, 2, 3, -3, 7.25, -10.5,
    -129, -128.75, 127.75, 128, 255.75, 256, -32769, -32768.5, 32767.5, 32768, 65535.5, 65536,
    -2147483649, -2147483648.75, -2147483648, 2147483647.75, 2147483648, 4294967295.75, 4294967296,
    -9223372036854775808d, 9223372036854775808d, 18446744073709551616d,
    double.NegativeInfinity, double.PositiveInfinity, double.NaN
];
float[] singles = [
    ..Array.ConvertAll(common, x => (float)x), float.Epsilon, -float.Epsilon,
    float.MaxValue, float.MinValue, BitConverter.UInt32BitsToSingle(0x00800000),
    BitConverter.UInt32BitsToSingle(0x007fffff), BitConverter.UInt32BitsToSingle(0x7fc00023),
    BitConverter.UInt32BitsToSingle(0x7f800123), float.BitDecrement(9223372036854775808f),
    float.BitDecrement(18446744073709551616f), float.BitDecrement(-9223372036854775808f)
];
double[] doubles = [
    ..common, double.Epsilon, -double.Epsilon, double.MaxValue, double.MinValue,
    BitConverter.UInt64BitsToDouble(0x0010000000000000), BitConverter.UInt64BitsToDouble(0x000fffffffffffff),
    BitConverter.UInt64BitsToDouble(0x7ff8000000000023), BitConverter.UInt64BitsToDouble(0x7ff0000000000123),
    double.BitDecrement(9223372036854775808d), double.BitDecrement(18446744073709551616d),
    double.BitDecrement(-9223372036854775808d), double.BitIncrement((double)float.MaxValue),
    1d + Math.ScaleB(1d, -24), 1d + Math.ScaleB(3d, -24),
    BitConverter.UInt64BitsToDouble(0x47effffff0000000), BitConverter.UInt64BitsToDouble(0x47efffffefffffff)
];
Probe("f32", singles, x => BitConverter.SingleToUInt32Bits(x), true);
Probe("f64", doubles, BitConverter.DoubleToUInt64Bits, true);
Probe<int>("i32", [0, 1, -1, int.MinValue, int.MaxValue, 16777215, 16777217, 16777219],
           x => unchecked((uint)x), false);
Probe<long>("i64", [0, 1, -1, long.MinValue, long.MaxValue, 9007199254740991, 9007199254740993,
                    9007199254740995, -9007199254740993], x => unchecked((ulong)x), false);
Console.WriteLine($".NET {Environment.Version} {singles.Length} float {doubles.Length} double {count} cases");
