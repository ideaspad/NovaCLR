using System;
using System.Collections.Generic;
using System.Linq;
using System.Numerics;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.Json;

public static class Numbers
{
    private static T Identity<T>() where T : INumberBase<T> => T.Zero;
    private static T Plus<T>(T left, T right) where T : INumberBase<T> => unchecked(left + right);
    private static T CheckedPlus<T>(T left, T right) where T : INumberBase<T> => checked(left + right);

    public static int Zero(int x) => x ^ Identity<int>();
    public static int Wrap(int x) => Plus(x, 1);
    public static int Positive(int x)
    {
        try { return CheckedPlus(x, 1); }
        catch (OverflowException) { return -97; }
    }
    public static int Negative(int x)
    {
        try { return CheckedPlus(x, -1); }
        catch (OverflowException) { return 97; }
    }
}

public static class Reference
{
    private static readonly Dictionary<ushort, OpCode> Ops = typeof(OpCodes).GetFields()
        .Where(f => f.FieldType == typeof(OpCode)).Select(f => (OpCode)f.GetValue(null)!)
        .ToDictionary(op => (ushort)op.Value);

    private static IEnumerable<(int Offset, int Token, int Constraint)> Calls(MethodInfo method)
    {
        var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
        int constraint = 0;
        for (int pos = 0; pos < bytes.Length;)
        {
            int start = pos;
            ushort code = bytes[pos++];
            if (code == 0xfe) code = (ushort)(0xfe00 | bytes[pos++]);
            var op = Ops[code];
            if (op == OpCodes.Call)
                yield return (start, BitConverter.ToInt32(bytes, pos), constraint);
            constraint = op == OpCodes.Constrained ? BitConverter.ToInt32(bytes, pos) : 0;
            pos += op.OperandType switch {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => checked(4 + 4 * BitConverter.ToInt32(bytes, pos)),
                _ => 4
            };
            if (pos > bytes.Length) throw new BadImageFormatException("Truncated IL");
        }
    }

    private static void Map(MethodInfo method, MetadataReader md)
    {
        var args = method.GetGenericArguments();
        foreach (var (offset, token, constraint) in Calls(method))
        {
            if (constraint == 0) continue;
            var declaration = (MethodInfo)method.Module.ResolveMethod(token, null, args)!;
            if (declaration.Name is not ("get_Zero" or "op_Addition" or "op_CheckedAddition")) continue;
            var receiver = method.Module.ResolveType(constraint, null, args);
            var face = declaration.DeclaringType!;
            Type expected = declaration.Name == "get_Zero" ? typeof(INumberBase<int>) :
                typeof(IAdditionOperators<int, int, int>);
            if (receiver != typeof(int) || !declaration.IsStatic || !declaration.IsVirtual ||
                face != expected || declaration.Module != receiver.Module)
                throw new InvalidOperationException("Expected a closed CoreLib static interface");
            var map = receiver.GetInterfaceMap(face);
            int index = Enumerable.Range(0, map.InterfaceMethods.Length)
                .Single(i => map.InterfaceMethods[i] == declaration);
            var target = map.TargetMethods[index];
            if (target.DeclaringType != receiver || !target.IsStatic || target.IsAbstract ||
                target.ReturnType != declaration.ReturnType || !target.GetParameters()
                    .Select(p => p.ParameterType).SequenceEqual(declaration.GetParameters().Select(p => p.ParameterType)))
                throw new InvalidOperationException("Signature mismatch");
            var type = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.EntityHandle(receiver.MetadataToken));
            var link = type.GetMethodImplementations().Single(h => {
                var impl = md.GetMethodImplementation(h);
                if (MetadataTokens.GetToken(impl.MethodBody) != target.MetadataToken) return false;
                return receiver.Module.ResolveMethod(MetadataTokens.GetToken(impl.MethodDeclaration)) == declaration;
            });
            var member = md.GetMethodImplementation(link).MethodDeclaration;
            // Exercise the concrete MethodImpl on the reference runtime separately
            // from the constrained wrappers. The Sum call sites are metadata only.
            if (method.DeclaringType == typeof(Numbers))
            {
                if (declaration.Name == "get_Zero")
                {
                    if (target.CreateDelegate<Func<int>>()() != 0)
                        throw new InvalidOperationException("Wrong concrete zero");
                }
                else
                {
                    var add = target.CreateDelegate<Func<int, int, int>>();
                    if (add(7, -3) != 4) throw new InvalidOperationException("Wrong concrete sum");
                    if (declaration.Name == "op_CheckedAddition")
                    {
                        try
                        {
                            add(int.MaxValue, 1);
                            throw new InvalidOperationException("Missing concrete overflow");
                        }
                        catch (OverflowException) { }
                    }
                    else if (add(int.MaxValue, 1) != int.MinValue)
                        throw new InvalidOperationException("Wrong concrete wrap");
                }
            }
            Console.Error.WriteLine(JsonSerializer.Serialize(new {
                source = method.Module.Name, source_mvid = method.Module.ModuleVersionId,
                caller = method.Name, method = $"{method.MetadataToken:X8}", offset = $"IL_{offset:X4}",
                constraint = $"{constraint:X8}", operand = $"{token:X8}", receiver = receiver.FullName,
                module = target.Module.Name, mvid = target.Module.ModuleVersionId,
                face = face.ToString(), name = declaration.Name, slot = $"{declaration.MetadataToken:X8}",
                abstract_slot = declaration.IsAbstract, implementation = target.Name,
                slot_signature = Convert.ToHexString(declaration.Module.ResolveSignature(declaration.MetadataToken)),
                method_impl = $"{MetadataTokens.GetToken(link):X8}",
                declaration = $"{MetadataTokens.GetToken(member):X8}", target = $"{target.MetadataToken:X8}",
                signature = Convert.ToHexString(target.Module.ResolveSignature(target.MetadataToken)),
                il = Convert.ToHexString(target.GetMethodBody()!.GetILAsByteArray()!)
            }));
        }
    }

    public static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14) || !OperatingSystem.IsWindows() ||
            System.Runtime.InteropServices.RuntimeInformation.ProcessArchitecture !=
                System.Runtime.InteropServices.Architecture.X64)
            throw new InvalidOperationException("Wrong reference runtime");
        using var pe = new PEReader(System.IO.File.OpenRead(typeof(int).Assembly.Location));
        var md = pe.GetMetadataReader();
        Console.Error.WriteLine(typeof(int).Assembly.Location);
        Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
        var flags = BindingFlags.Static | BindingFlags.DeclaredOnly;
        foreach (var helper in typeof(Numbers).GetMethods(flags | BindingFlags.NonPublic))
            Map(helper.MakeGenericMethod(typeof(int)), md);
        foreach (var sum in typeof(Enumerable).GetMethods(flags | BindingFlags.NonPublic)
                 .Where(m => m.Name == "Sum" && m.GetGenericArguments().Length == 2))
            Map(sum.MakeGenericMethod(typeof(int), typeof(int)), md);
        foreach (var wrapper in typeof(Numbers).GetMethods(flags | BindingFlags.Public))
        {
            var (offset, token, _) = Calls(wrapper).Single();
            var helper = wrapper.Module.ResolveMethod(token)!;
            if (helper.DeclaringType != typeof(Numbers) || helper.GetGenericArguments().Single() != typeof(int))
                throw new InvalidOperationException("Wrong local call");
            Console.Error.WriteLine(JsonSerializer.Serialize(new {
                entry = wrapper.Name, method = $"{wrapper.MetadataToken:X8}", offset = $"IL_{offset:X4}",
                operand = $"{token:X8}", target = $"{helper.MetadataToken:X8}", helper = helper.Name
            }));
            int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
            var values = Array.ConvertAll(inputs, wrapper.CreateDelegate<Converter<int, int>>());
            Console.WriteLine($"Numbers\t{wrapper.Name}\t{string.Join('\t', values)}");
        }
    }
}
