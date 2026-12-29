using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Emit MemberRef calls to the real public operators. The C# operators
// normally compile to conversion instructions and would not exercise the binder.
static class EmitNativeConversions
{
    static int Observe(MethodInfo method, int x, TextWriter faults)
    {
        try { return (int)method.Invoke(null, new object[] { x }); }
        catch (TargetInvocationException ex) when (ex.InnerException is OverflowException)
        {
            faults.WriteLine($"{method.Name}\t{x}\t{ex.InnerException.GetType().FullName}");
            return 0;
        }
    }

    static void Main()
    {
        if (IntPtr.Size != 8) throw new PlatformNotSupportedException("This reference input requires x64.");
        var metadata = new MetadataBuilder();
        var bodies = new BlobBuilder();
        var stream = new MethodBodyStreamEncoder(bodies);
        const string moduleName = "NativeConversions";
        var system = metadata.GetOrAddString("System");
        var version = new Version(10, 0, 0, 0);
        var runtimeName = Assembly.Load("System.Runtime").GetName();
        if (runtimeName.Version != version) throw new InvalidOperationException("wrong runtime");
        metadata.AddModule(0, metadata.GetOrAddString(moduleName + ".dll"),
            metadata.GetOrAddGuid(new Guid("fe3733e7-878d-4478-bafb-d1416d341dc6")), default, default);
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
        using var sites = new StreamWriter("sites.tsv");
        foreach (var type in new[] { typeof(nint), typeof(nuint) })
        {
            bool unsigned = type == typeof(nuint);
            var owner = metadata.AddTypeReference(runtime, system, metadata.GetOrAddString(type.Name));
            foreach (var wide in new[] { false, true })
            foreach (var from in new[] { true, false })
            {
                var other = unsigned ? (wide ? typeof(ulong) : typeof(uint)) : (wide ? typeof(long) : typeof(int));
                var input = from ? other : type;
                var output = from ? type : other;
                var target = type.GetMethods(BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly)
                    .Single(m => m.Name == "op_Explicit" && m.ReturnType == output &&
                                 m.GetParameters().Single().ParameterType == input);
                var signature = target.Module.ResolveSignature(target.MetadataToken);
                var reference = metadata.AddMemberReference(owner, metadata.GetOrAddString(target.Name),
                    metadata.GetOrAddBlob(signature));
                var name = input.Name + "To" + output.Name;
                var il = new InstructionEncoder(new BlobBuilder());
                il.LoadArgument(0);
                if (wide || !from)
                {
                    il.OpCode(ILOpCode.Conv_i8);
                    il.LoadConstantI4(32);
                    il.OpCode(ILOpCode.Shl);
                    il.LoadArgument(0);
                    il.OpCode(ILOpCode.Conv_u8);
                    il.OpCode(ILOpCode.Or);
                }
                if (!from) il.OpCode(unsigned ? ILOpCode.Conv_u : ILOpCode.Conv_i);
                var offset = il.Offset;
                il.Call(reference);
                if (wide || from)
                {
                    il.OpCode(ILOpCode.Conv_i8);
                    il.OpCode(ILOpCode.Dup);
                    il.LoadConstantI4(32);
                    il.OpCode(ILOpCode.Shr_un);
                    il.OpCode(ILOpCode.Add);
                    il.OpCode(ILOpCode.Conv_i4);
                }
                il.OpCode(ILOpCode.Ret);
                int body = stream.AddMethodBody(il, maxStack: 3);
                var caller = metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
                    MethodImplAttributes.IL, metadata.GetOrAddString(name), callerSignature, body,
                    MetadataTokens.ParameterHandle(1));
                var raw = Convert.ToHexString(target.GetMethodBody().GetILAsByteArray());
                sites.WriteLine($"{name}\t{MetadataTokens.GetToken(caller):X8}\tIL_{offset:X4}\t" +
                    $"{MetadataTokens.GetToken(reference):X8}\t{target.MetadataToken:X8}\t{type.FullName}::{target.Name}\t" +
                    $"{Convert.ToHexString(signature)}\t{raw}");
            }
        }
        var pe = new ManagedPEBuilder(new PEHeaderBuilder(imageCharacteristics:
            Characteristics.ExecutableImage | Characteristics.Dll), new MetadataRootBuilder(metadata),
            bodies, flags: CorFlags.ILOnly, deterministicIdProvider: _ => new BlobContentId(
                new Guid("a3ae0bf7-ecce-4aa8-a9ad-98e7a30179b9"), 0));
        var bytes = new BlobBuilder();
        pe.Serialize(bytes);
        var data = bytes.ToArray();
        File.WriteAllBytes(moduleName + ".dll", data);
        var probe = Assembly.Load(data).GetType(moduleName, true);
        using var faults = new StreamWriter("faults.tsv");
        foreach (var method in probe.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)
                                    .OrderBy(m => m.MetadataToken))
        {
            var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }
                .Select(x => Observe(method, x, faults));
            Console.WriteLine($"{moduleName}\t{method.Name}\t{string.Join("\t", values)}");
        }
    }
}
