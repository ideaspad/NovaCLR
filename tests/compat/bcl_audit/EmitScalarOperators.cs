using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Emit MemberRef calls to the real public operators. The C# operators
// normally compile to compare instructions and would not exercise the binder.
static class EmitScalarOperators
{
    static readonly string[] Methods = {
        "op_Equality", "op_Inequality", "op_LessThan", "op_GreaterThan",
        "op_LessThanOrEqual", "op_GreaterThanOrEqual", "DegreesToRadians", "RadiansToDegrees"
    };

    static void Main()
    {
        var metadata = new MetadataBuilder();
        var bodies = new BlobBuilder();
        var stream = new MethodBodyStreamEncoder(bodies);
        const string moduleName = "ScalarOperators";
        var system = metadata.GetOrAddString("System");
        var version = new Version(10, 0, 0, 0);
        var runtimeName = Assembly.Load("System.Runtime").GetName();
        if (runtimeName.Version != version) throw new InvalidOperationException("wrong runtime");
        metadata.AddModule(0, metadata.GetOrAddString(moduleName + ".dll"),
            metadata.GetOrAddGuid(new Guid("95180ca6-878d-4478-bafb-d1416d341dc6")), default, default);
        metadata.AddAssembly(metadata.GetOrAddString(moduleName), new Version(1, 0, 0, 0),
            default, default, 0, AssemblyHashAlgorithm.Sha256);
        var runtime = metadata.AddAssemblyReference(metadata.GetOrAddString("System.Runtime"),
            version, default, metadata.GetOrAddBlob(runtimeName.GetPublicKeyToken()), 0, default);
        var root = metadata.AddTypeReference(runtime, system, metadata.GetOrAddString("Object"));
        var firstField = MetadataTokens.FieldDefinitionHandle(1);
        var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
        metadata.AddTypeDefinition(TypeAttributes.NotPublic, default, metadata.GetOrAddString("<Module>"),
            default, firstField, firstMethod);
        metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
            default, metadata.GetOrAddString(moduleName), root, firstField, firstMethod);
        var callerSignature = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
        using var sites = new StreamWriter("operators.tsv");
        foreach (var type in new[] { typeof(float), typeof(double) })
        {
            bool single = type == typeof(float);
            var convert = single ? ILOpCode.Conv_r4 : ILOpCode.Conv_r8;
            var owner = metadata.AddTypeReference(runtime, system, metadata.GetOrAddString(type.Name));
            foreach (string method in Methods)
            {
                bool comparison = method.StartsWith("op_", StringComparison.Ordinal);
                var name = type.Name + (comparison ? method.Substring(3) : method);
                var target = type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)
                    .Single(m => m.Name == method && !m.IsGenericMethod);
                var signature = target.Module.ResolveSignature(target.MetadataToken);
                byte tag = single ? (byte)12 : (byte)13;
                byte[] expected = comparison ? new byte[] { 0, 2, 2, tag, tag } : new byte[] { 0, 1, tag, tag };
                if (!signature.SequenceEqual(expected)) throw new InvalidOperationException("wrong signature " + name);
                var reference = metadata.AddMemberReference(owner, metadata.GetOrAddString(method),
                    metadata.GetOrAddBlob(signature));
                var il = new InstructionEncoder(new BlobBuilder());
                il.LoadArgument(0);
                if (comparison)
                {
                    // (float)x / x is NaN at 0, one elsewhere. Across the five
                    // test inputs this yields unordered, equal, less and greater.
                    il.OpCode(convert);
                    il.OpCode(ILOpCode.Dup);
                    il.OpCode(ILOpCode.Div);
                    il.LoadArgument(0);
                }
                else
                {
                    il.LoadConstantI4(1009);
                    il.OpCode(ILOpCode.Rem);
                }
                il.OpCode(convert);
                var offset = il.Offset;
                il.Call(reference);
                if (!comparison)
                {
                    if (single) il.LoadConstantR4(10000f);
                    else il.LoadConstantR8(10000d);
                    il.OpCode(ILOpCode.Mul);
                    il.OpCode(ILOpCode.Conv_i4);
                }
                il.OpCode(ILOpCode.Ret);
                int body = stream.AddMethodBody(il, maxStack: 2);
                var caller = metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
                    MethodImplAttributes.IL, metadata.GetOrAddString(name), callerSignature, body,
                    MetadataTokens.ParameterHandle(1));
                var raw = Convert.ToHexString(target.GetMethodBody().GetILAsByteArray());
                sites.WriteLine($"{name}\t{MetadataTokens.GetToken(caller):X8}\tIL_{offset:X4}\t" +
                    $"{MetadataTokens.GetToken(reference):X8}\t{target.MetadataToken:X8}\t{type.FullName}::{method}\t" +
                    $"{Convert.ToHexString(signature)}\t{raw}");
            }
        }
        var pe = new ManagedPEBuilder(new PEHeaderBuilder(imageCharacteristics:
            Characteristics.ExecutableImage | Characteristics.Dll), new MetadataRootBuilder(metadata),
            bodies, flags: CorFlags.ILOnly, deterministicIdProvider: _ => new BlobContentId(
                new Guid("3a148210-ecce-4aa8-a9ad-98e7a30179b9"), 0));
        var bytes = new BlobBuilder();
        pe.Serialize(bytes);
        var data = bytes.ToArray();
        File.WriteAllBytes(moduleName + ".dll", data);
        var probe = Assembly.Load(data).GetType(moduleName, true);
        using var oracle = new StreamWriter("oracle.tsv");
        foreach (var method in probe.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)
                                    .OrderBy(m => m.MetadataToken))
        {
            var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }
                .Select(x => (int)method.Invoke(null, new object[] { x }));
            oracle.WriteLine($"{moduleName}\t{method.Name}\t{string.Join("\t", values)}");
        }
    }
}
