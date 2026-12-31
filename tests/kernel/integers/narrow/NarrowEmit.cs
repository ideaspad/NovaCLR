using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;

internal static class NarrowEmit
{
    private static readonly int[] Inputs =
    {
        int.MinValue, -65537, -65536, -32769, -32768, -32767, -259, -129, -128, -127,
        -2, -1, 0, 1, 2, 126, 127, 128, 129, 254, 255, 256, 32767, 32768, 32769,
        65534, 65535, 65536, int.MaxValue
    };

    private static void Main()
    {
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected .NET 10.0.14 Windows x64");
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Emit();
        var type = Assembly.LoadFrom(Path.GetFullPath("Narrow.dll")).GetType("Independent.Narrow", true);
        foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            if (method.ReturnType != typeof(int) || method.GetParameters()[0].ParameterType != typeof(int))
                continue;
            foreach (int input in Inputs)
                Console.WriteLine($"{method.Name},{input},{method.Invoke(null, new object[] { input })}");
        }
    }

    // C# usually inserts explicit conversions. This assembly tests the actual
    // storage boundaries without a conv instruction masking a missing extension.
    private static void Emit()
    {
        var md = new MetadataBuilder();
        var il = new BlobBuilder();
        var bodies = new MethodBodyStreamEncoder(il);
        var id = new Guid("03842a64-9eca-45d9-932a-411d8d692b72");
        StringHandle Name(string text) => md.GetOrAddString(text);
        BlobHandle Blob(string hex) => md.GetOrAddBlob(Convert.FromHexString(hex));
        md.AddModule(0, Name("Narrow.dll"), md.GetOrAddGuid(id), default, default);
        md.AddAssembly(Name("Narrow"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
            default, Blob("B03F5F7F11D50A3A"), 0, default);
        var obj = md.AddTypeReference(runtime, Name("System"), Name("Object"));
        var field = MetadataTokens.FieldDefinitionHandle(1);
        var first = MetadataTokens.MethodDefinitionHandle(1);
        md.AddTypeDefinition(0, default, Name("<Module>"), default, field, first);
        md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed |
            TypeAttributes.BeforeFieldInit, Name("Independent"), Name("Narrow"), obj, field, first);

        // Boolean, Char, SByte, Byte, Int16, UInt16.
        foreach (string t in new[] { "02", "03", "04", "05", "06", "07" })
        {
            var locals = md.AddStandaloneSignature(Blob("0701" + t));
            MethodDefinitionHandle Add(string name, InstructionEncoder code, string signature = "00010808")
            {
                int offset = bodies.AddMethodBody(code, 2, locals);
                return md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static |
                    MethodAttributes.HideBySig, MethodImplAttributes.IL, Name(name + t), Blob(signature),
                    offset, MetadataTokens.ParameterHandle(1));
            }

            // Both helpers are public for direct negative resolution checks.
            var identity = new InstructionEncoder(new BlobBuilder());
            identity.LoadArgument(0);
            identity.OpCode(ILOpCode.Ret);
            var narrow = Add("Narrow", identity, "0001" + t + "08");
            var arg = Add("ReadArg", identity, "000108" + t);

            void Wrapper(string name, MethodDefinitionHandle target)
            {
                var call = new InstructionEncoder(new BlobBuilder());
                call.LoadArgument(0);
                call.Call(target);
                call.OpCode(ILOpCode.Ret);
                Add(name, call);
            }
            Wrapper("Return", narrow);
            Wrapper("Arg", arg);

            var local = new InstructionEncoder(new BlobBuilder());
            local.LoadArgument(0);
            local.StoreLocal(0);
            local.LoadLocal(0);
            local.OpCode(ILOpCode.Ret);
            Add("Local", local);

            var addr = new InstructionEncoder(new BlobBuilder());
            addr.LoadLocalAddress(0);
            addr.LoadArgument(0);
            addr.OpCode(t is "02" or "04" or "05" ? ILOpCode.Stind_i1 : ILOpCode.Stind_i2);
            addr.LoadLocal(0);
            addr.OpCode(ILOpCode.Ret);
            Add("Indirect", addr);
        }
        var image = new ManagedPEBuilder(
            new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
            new MetadataRootBuilder(md), il, flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(id, 0x41e56728));
        var bytes = new BlobBuilder();
        image.Serialize(bytes);
        File.WriteAllBytes("Narrow.dll", bytes.ToArray());
    }
}
