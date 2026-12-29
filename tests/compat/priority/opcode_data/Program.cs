using System.Globalization;
using System.Reflection;
using System.Reflection.Emit;

if (Environment.Version != new Version(10, 0, 14))
    throw new InvalidOperationException("Expected .NET 10.0.14");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var fields = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
foreach (var field in fields.OrderBy(f => f.Name, StringComparer.Ordinal))
{
    if (field.FieldType != typeof(OpCode) || !field.IsInitOnly || field.GetValue(null) is not OpCode op)
        throw new InvalidDataException(field.Name);
    Write(field.Name, op);
}
OpCode empty = default;
Write("default", empty);
Console.WriteLine($"NullName\t{empty.Name is null}");
Console.WriteLine($"EqualsNop\t{empty.Equals(OpCodes.Nop)}\t{empty == OpCodes.Nop}\t{empty != OpCodes.Nop}");

static void Write(string field, OpCode op)
{
    Console.WriteLine(string.Join("\t", field, op.Name, op.Value, op.Size,
                                  (int)op.FlowControl, (int)op.OpCodeType, (int)op.OperandType,
                                  (int)op.StackBehaviourPop, (int)op.StackBehaviourPush,
                                  OpCodes.TakesSingleByteArgument(op) ? "true" : "false",
                                  op.EvaluationStackDelta));
}
