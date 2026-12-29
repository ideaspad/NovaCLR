using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version != new Version(10, 0, 10))
    throw new InvalidOperationException(Environment.Version.ToString());

var operations = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(field => (OpCode)field.GetValue(null)).ToDictionary(op => (ushort)op.Value);
var counts = new Dictionary<string, int>();
var members = new Dictionary<string, (Type Owner, string Signature)>
{
    ["get_Target"] = (typeof(Delegate), "20001C"),
    ["get_HasSingleTarget"] = (typeof(Delegate), "200002"),
    ["Clone"] = (typeof(Delegate), "20001C"),
    ["Equals"] = (typeof(object), "2001021C")
};
var cases = typeof(Cases).GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
foreach (var method in cases)
{
    var il = method.GetMethodBody().GetILAsByteArray();
    for (int pc = 0; pc < il.Length;)
    {
        ushort code = il[pc++];
        if (code == 0xfe) code = (ushort)(0xfe00 | il[pc++]);
        var op = operations[code];
        if (op == OpCodes.Ldelem_Ref || op == OpCodes.Stelem_Ref || op == OpCodes.Ldlen ||
            (op == OpCodes.Newarr && method.Module.ResolveType(BitConverter.ToInt32(il, pc)) == typeof(Delegate)))
            counts[op.Name] = counts.GetValueOrDefault(op.Name) + 1;
        if (op == OpCodes.Ldvirtftn || op == OpCodes.Ldftn || op == OpCodes.Call || op == OpCodes.Callvirt)
        {
            int token = BitConverter.ToInt32(il, pc);
            var target = method.Module.ResolveMethod(token);
            if (op == OpCodes.Ldftn && target.DeclaringType == typeof(ReceiverExtensions))
            {
                if (!target.IsStatic || il[pc + 4] != OpCodes.Newobj.Value)
                    throw new InvalidOperationException("Missing static method group");
                var ctor = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc + 5));
                var invoke = ctor.DeclaringType.GetMethod("Invoke");
                var signatureTypes = target.GetParameters().Select(p => p.ParameterType).ToArray();
                var parameters = invoke.GetParameters().Select(p => p.ParameterType);
                if (!ctor.IsConstructor || signatureTypes.Length != 2 ||
                    (signatureTypes[0] != typeof(Receiver) && signatureTypes[0] != typeof(object)) ||
                    signatureTypes[1] != typeof(int) || invoke.ReturnType != typeof(int))
                    throw new InvalidOperationException("Unexpected static signature");
                string shape = parameters.SequenceEqual(signatureTypes) ? "openStatic" :
                    parameters.SequenceEqual(signatureTypes.Skip(1)) ? "closedStatic" :
                    throw new InvalidOperationException("Mismatched method group");
                counts[shape] = counts.GetValueOrDefault(shape) + 1;
            }
            bool arrayCombine = target.Name == "Combine" && target.GetParameters().Length == 1;
            if (target.Name == "GetInvocationList" || arrayCombine)
            {
                string name = arrayCombine ? "CombineArray" : target.Name;
                var parameters = arrayCombine ? new[] { typeof(Delegate[]) } : Type.EmptyTypes;
                if (op != (arrayCombine ? OpCodes.Call : OpCodes.Callvirt) || (token >> 24) != 0x0a ||
                    target.DeclaringType != typeof(Delegate) || target is not MethodInfo memberInfo ||
                    memberInfo.ReturnType != (arrayCombine ? typeof(Delegate) : typeof(Delegate[])) ||
                    !memberInfo.GetParameters().Select(p => p.ParameterType).SequenceEqual(parameters))
                    throw new InvalidOperationException($"Unexpected binding {op} {target}");
                if (!counts.ContainsKey(name))
                    Console.Error.WriteLine($"{token:X8} System.Delegate.{name} {Convert.ToHexString(method.Module.ResolveSignature(token))}");
            }
            if (members.TryGetValue(target.Name, out var member))
            {
                string signature = Convert.ToHexString(method.Module.ResolveSignature(token));
                if (op != OpCodes.Callvirt || (token >> 24) != 0x0a ||
                    target.DeclaringType != member.Owner || signature != member.Signature)
                    throw new InvalidOperationException($"Unexpected binding {op} {target} {signature}");
                if (!counts.ContainsKey(target.Name))
                    Console.Error.WriteLine($"{token:X8} {member.Owner}.{target.Name} {signature}");
            }
            if (target.Name == "RemoveAll")
            {
                if (op != OpCodes.Call || (token >> 24) != 0x0a || target.DeclaringType != typeof(Delegate) ||
                    target is not MethodInfo info || info.ReturnType != typeof(Delegate) ||
                    !info.GetParameters().Select(p => p.ParameterType).SequenceEqual(new[] { typeof(Delegate), typeof(Delegate) }))
                    throw new InvalidOperationException("Unexpected RemoveAll signature");
                if (!counts.ContainsKey(target.Name))
                    Console.Error.WriteLine($"{token:X8} System.Delegate.RemoveAll {Convert.ToHexString(method.Module.ResolveSignature(token))}");
            }
            bool pointer = op == OpCodes.Ldvirtftn || op == OpCodes.Ldftn;
            if (pointer || target.DeclaringType == typeof(Delegate) ||
                (target.DeclaringType == typeof(object) && target.Name == "Equals"))
            {
                string key = pointer ? op.Name : arrayCombine ? "CombineArray" : target.Name;
                counts[key] = counts.GetValueOrDefault(key) + 1;
            }
        }
        pc += op.OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineI or OperandType.ShortInlineBrTarget or OperandType.ShortInlineVar => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineMethod or OperandType.InlineBrTarget or OperandType.InlineField or
            OperandType.InlineI or OperandType.InlineType => 4,
            _ => throw new InvalidOperationException(op.Name)
        };
    }
}
foreach (string name in new[] { "ldvirtftn", "ldftn", "op_Equality", "op_Inequality", "Combine", "Remove",
                                 "get_Target", "get_HasSingleTarget", "Equals", "RemoveAll",
                                 "GetInvocationList", "CombineArray", "Clone",
                                 "newarr", "ldelem.ref", "stelem.ref", "ldlen", "openStatic", "closedStatic" })
{
    if (!counts.ContainsKey(name)) throw new InvalidOperationException("Missing " + name);
    Console.Error.WriteLine($"{name} {counts[name]}");
}
foreach (var method in cases)
foreach (int x in new[] { int.MinValue, -37, -1, 0, 1, 2, 43, int.MaxValue })
{
    string result;
    try
    {
        result = method.Invoke(null, new object[] { x }).ToString();
    }
    catch (TargetInvocationException error)
        when (error.InnerException is DivideByZeroException or NullReferenceException or ArgumentException
              or IndexOutOfRangeException)
    {
        result = error.InnerException.GetType().FullName;
    }
    Console.WriteLine($"{method.Name} {x} {result}");
}
