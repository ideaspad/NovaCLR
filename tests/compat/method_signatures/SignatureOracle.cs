using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

// Use the same SignatureDecoder callbacks as the TypeSpec differential.
// Only the locally emitted field owner is loaded for reflection.
internal static class SignatureOracle
{
    private static void TypedFields()
    {
        // C# disallows a TypedReference field declaration. Emit actual CLI
        // definitions on a byref-like value type, then import both fields.
        var definitions = new PersistedAssemblyBuilder(new AssemblyName("TypedFields"), typeof(object).Assembly);
        var module = definitions.DefineDynamicModule("TypedFields.dll");
        var type = module.DefineType("SlotOwner", TypeAttributes.Public | TypeAttributes.SequentialLayout |
                                     TypeAttributes.Sealed, typeof(ValueType));
        type.SetCustomAttribute(new CustomAttributeBuilder(
            typeof(IsByRefLikeAttribute).GetConstructor(Type.EmptyTypes), []));
        type.DefineField("Slot", typeof(TypedReference), FieldAttributes.Public);
        type.DefineField("Modified", typeof(TypedReference), [typeof(IsVolatile)], [typeof(IsConst)],
                         FieldAttributes.Public);
        type.CreateType();
        definitions.Save("TypedFields.dll");

        var context = new AssemblyLoadContext("TypedFields", isCollectible: true);
        try
        {
            using var stream = File.OpenRead("TypedFields.dll");
            var owner = context.LoadFromStream(stream).GetType("SlotOwner", true);
            if (!owner.IsValueType || !owner.IsByRefLike) throw new InvalidDataException("Wrong field owner");
            var references = new PersistedAssemblyBuilder(new AssemblyName("TypedRefs"), typeof(object).Assembly);
            var importer = references.DefineDynamicModule("TypedRefs.dll");
            foreach (string name in new[] { "Slot", "Modified" })
            {
                var field = owner.GetField(name);
                var required = field.GetRequiredCustomModifiers();
                var optional = field.GetOptionalCustomModifiers();
                if (field.IsStatic || field.FieldType != typeof(TypedReference) ||
                    (name == "Slot" ? required.Length != 0 || optional.Length != 0 :
                     required.Length != 1 || required[0] != typeof(IsVolatile) ||
                     optional.Length != 1 || optional[0] != typeof(IsConst)))
                    throw new InvalidDataException("Unexpected TypedReference field " + name);
                importer.GetFieldMetadataToken(field);
            }
            references.Save("TypedRefs.dll");
        }
        finally { context.Unload(); }
        Export("TypedFields.dll", "TypedFields.txt", false);
        Export("TypedRefs.dll", "TypedRefs.txt", false);
    }

    private static void Export(string dll, string report, bool onlyDefinitions, bool catalog = false)
    {
        using var input = File.OpenRead(dll);
        using var pe = new PEReader(input);
        if (catalog && !pe.HasMetadata)
        {
            Console.WriteLine($"No CLI metadata in {Path.GetFileName(dll)}");
            File.WriteAllText(Path.ChangeExtension(report, ".native"), "No CLI metadata\n");
            return;
        }
        MetadataReader reader = pe.GetMetadataReader();
        var provider = new Oracle();
        var mvid = reader.GetGuid(reader.GetModuleDefinition().Mvid);
        int heap = pe.PEHeaders.MetadataStartOffset + reader.GetHeapMetadataOffset(HeapIndex.Blob);
        int fields = reader.FieldDefinitions.Count;
        int definitions = reader.MethodDefinitions.Count;
        int references = onlyDefinitions ? 0 : reader.MemberReferences.Count;
        int standalone = onlyDefinitions ? 0 : reader.GetTableRowCount(TableIndex.StandAloneSig);
        int types = onlyDefinitions ? 0 : reader.GetTableRowCount(TableIndex.TypeSpec);
        int methods = onlyDefinitions ? 0 : reader.GetTableRowCount(TableIndex.MethodSpec);
        using var output = File.CreateText(report);
        output.WriteLine($"{Convert.ToHexString(mvid.ToByteArray())} {fields} {definitions} {references} " +
                         $"{standalone} {types} {methods}");

        void Emit(EntityHandle handle, BlobHandle blob, MethodSignature<string>? method, string other = "-",
                  int target = 0)
        {
            int length = reader.GetBlobReader(blob).Length;
            int prefix = length < 128 ? 1 : length < 16384 ? 2 : 4;
            int offset = heap + MetadataTokens.GetHeapOffset(blob) + prefix;
            string signature = method.HasValue ? provider.GetFunctionPointerType(method.Value) : other;
            output.WriteLine($"{MetadataTokens.GetToken(handle)} {offset} {length} " +
                             $"{method?.GenericParameterCount ?? target} {signature}");
        }

        foreach (var handle in reader.FieldDefinitions)
        {
            var row = reader.GetFieldDefinition(handle);
            Emit(handle, row.Signature, null, $"field({row.DecodeSignature(provider, null)})");
        }
        foreach (var handle in reader.MethodDefinitions)
        {
            var row = reader.GetMethodDefinition(handle);
            Emit(handle, row.Signature, row.DecodeSignature(provider, null));
        }
        if (!onlyDefinitions)
        {
            foreach (var handle in reader.MemberReferences)
            {
                var row = reader.GetMemberReference(handle);
                if (row.GetKind() == MemberReferenceKind.Field)
                {
                    Emit(handle, row.Signature, null, $"field({row.DecodeFieldSignature(provider, null)})");
                }
                else
                {
                    Emit(handle, row.Signature, row.DecodeMethodSignature(provider, null));
                }
            }
            for (int i = 1; i <= standalone; ++i)
            {
                var handle = MetadataTokens.StandaloneSignatureHandle(i);
                var row = reader.GetStandaloneSignature(handle);
                if (row.GetKind() == StandaloneSignatureKind.Method)
                {
                    Emit(handle, row.Signature, row.DecodeMethodSignature(provider, null));
                }
                else
                {
                    var locals = row.DecodeLocalSignature(provider, null);
                    Emit(handle, row.Signature, null, $"locals({string.Join(',', locals)})");
                }
            }
            for (int i = 1; i <= types; ++i)
            {
                var handle = MetadataTokens.TypeSpecificationHandle(i);
                var row = reader.GetTypeSpecification(handle);
                Emit(handle, row.Signature, null, row.DecodeSignature(provider, null));
            }
            for (int i = 1; i <= methods; ++i)
            {
                var handle = MetadataTokens.MethodSpecificationHandle(i);
                var row = reader.GetMethodSpecification(handle);
                var arguments = row.DecodeSignature(provider, null);
                Emit(handle, row.Signature, null, string.Join(',', arguments), MetadataTokens.GetToken(row.Method));
            }
        }
        Console.WriteLine($"SRM {Path.GetFileName(dll)} {fields} FieldDef, {definitions} MethodDef, " +
                          $"{references} MemberRef, {standalone} StandAloneSig");
    }

    private static void ExportDirectory(string directory, string output)
    {
        Directory.CreateDirectory(output);
        string[] dlls = Directory.GetFiles(directory, "*.dll");
        Array.Sort(dlls, StringComparer.Ordinal);
        foreach (string dll in dlls)
        {
            Export(dll, Path.Combine(output, Path.GetFileName(dll) + ".txt"), false, true);
        }
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version.Major != 10)
        {
            throw new InvalidOperationException("Use .NET 10");
        }
        Console.WriteLine($"Runtime {Environment.Version}");
        Export(args[0], "Declarations.txt", false);
        Export(args[1], "Calls.txt", false);
        TypedFields();
        string core = typeof(object).Assembly.Location;
        if (args.Length >= 3 && args[2] == "--framework")
        {
            ExportDirectory(Path.GetDirectoryName(core), "runtime");
            if (args.Length == 4)
            {
                ExportDirectory(args[3], "reference");
            }
        }
        else
        {
            Export(core, "CoreLib.txt", true);
        }
        File.WriteAllText("core.path", core);
    }
}
