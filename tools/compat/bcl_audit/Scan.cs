using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.Json;

// Private stream between the metadata reader and the offline join. No candidate code is loaded.
if (args is ["--locate", var image, var position])
{
    // Resolve a loader diagnostic using file offsets, not an RVA or a bare token.
    using var pe = new PEReader(File.OpenRead(image));
    var md = pe.GetMetadataReader();
    var names = new Signatures(md, md.GetString(md.GetAssemblyDefinition().Name));
    var offset = int.Parse(position) - pe.PEHeaders.MetadataStartOffset;
    var methods = md.GetTableMetadataOffset(TableIndex.MethodDef);
    var stride = md.GetTableRowSize(TableIndex.MethodDef);
    var blobs = md.GetHeapMetadataOffset(HeapIndex.Blob);
    var matches = 0;
    foreach (var h in md.MethodDefinitions)
    {
        var m = md.GetMethodDefinition(h);
        var row = methods + (MetadataTokens.GetRowNumber(h) - 1) * stride;
        var length = md.GetBlobReader(m.Signature).Length;
        var start = blobs + MetadataTokens.GetHeapOffset(m.Signature) + (length < 128 ? 1 : length < 16384 ? 2 : 4);
        if (offset != row && (offset < start || offset >= start + length)) continue;
        var location = offset == row ? "MethodDef.RVA" : $"signature+{offset - start}";
        var attributes = m.GetCustomAttributes().Select(handle =>
        {
            var ctor = md.GetCustomAttribute(handle).Constructor;
            var type = ctor.Kind == HandleKind.MethodDefinition
                ? (EntityHandle)md.GetMethodDefinition((MethodDefinitionHandle)ctor).GetDeclaringType()
                : md.GetMemberReference((MemberReferenceHandle)ctor).Parent;
            return names.Type(type);
        });
        Console.WriteLine($"{Path.GetFileName(image)} {position} {location} {MetadataTokens.GetToken(h):X8} " +
            $"{names.Name(m.GetDeclaringType())}::{md.GetString(m.Name)} " +
            $"RVA={m.RelativeVirtualAddress:X8} flags={(int)m.Attributes:X4} impl={(int)m.ImplAttributes:X4} " +
            $"signature={Convert.ToHexString(md.GetBlobBytes(m.Signature))} attributes={string.Join(",", attributes)}");
        matches++;
    }
    if (matches == 0) throw new InvalidDataException("Offset outside MethodDef RVA and signature data");
    return;
}

bool basesOnly = args is [_, _, "--bases"];
bool instancesOnly = args is [_, _, "--instances"];
if (args.Length != 2 && !basesOnly && !instancesOnly)
    throw new ArgumentException("Expected runtime directory, output and optional --bases or --instances");
var codes = typeof(OpCodes).GetFields().Where(f => f.FieldType == typeof(OpCode))
    .Select(f => (OpCode)f.GetValue(null)!).ToDictionary(o => (int)(ushort)o.Value);
using var output = new StreamWriter(args[1], false);
void Emit(params object[] row) => output.WriteLine(JsonSerializer.Serialize(row));
foreach (var file in Directory.GetFiles(args[0], "*.dll").Order(StringComparer.Ordinal))
{
    using var pe = new PEReader(File.OpenRead(file));
    if (!pe.HasMetadata) continue;
    var md = pe.GetMetadataReader();
    var assembly = md.GetString(md.GetAssemblyDefinition().Name);
    var names = new Signatures(md, assembly);
    if (instancesOnly)
    {
        foreach (var th in md.TypeDefinitions)
        {
            var type = md.GetTypeDefinition(th);
            foreach (var mh in type.GetMethods())
            {
                var method = md.GetMethodDefinition(mh);
                Emit(assembly, Token(mh), type.GetGenericParameters().Count, method.GetGenericParameters().Count,
                    type.Attributes.HasFlag(TypeAttributes.Interface),
                    method.Attributes.HasFlag(MethodAttributes.Virtual));
            }
        }
        continue;
    }
    if (basesOnly)
    {
        foreach (var handle in md.TypeDefinitions)
        {
            var parent = md.GetTypeDefinition(handle).BaseType;
            if (!parent.IsNil) Emit(assembly, names.Name(handle), names.Type(parent));
        }
        continue;
    }
    string Token(EntityHandle h) => MetadataTokens.GetToken(h).ToString("X8");
    string Str(StringHandle h) => md.GetString(h);
    Emit("module", assembly, md.GetGuid(md.GetModuleDefinition().Mvid));
    foreach (var h in md.ExportedTypes)
    {
        var x = md.GetExportedType(h);
        if (x.IsForwarder && x.Implementation.Kind == HandleKind.AssemblyReference)
            Emit("forward", assembly, Signatures.Qualified(Str(x.Namespace), Str(x.Name)),
                Str(md.GetAssemblyReference((AssemblyReferenceHandle)x.Implementation).Name));
    }
    foreach (var th in md.TypeDefinitions)
    {
        var t = md.GetTypeDefinition(th);
        var owner = names.Name(th);
        foreach (var fh in t.GetFields())
        {
            var f = md.GetFieldDefinition(fh);
            Emit("field", owner, Str(f.Name), f.DecodeSignature(names, 0), Token(fh), (int)f.Attributes);
        }
        foreach (var ph in t.GetProperties())
        {
            var p = md.GetPropertyDefinition(ph);
            var a = p.GetAccessors();
            Emit("property", owner, Str(p.Name), Signatures.Method(p.DecodeSignature(names, 0)),
                new[] { a.Getter, a.Setter }.Concat(a.Others).Where(x => !x.IsNil).Select(x => Token(x)));
        }
        foreach (var eh in t.GetEvents())
        {
            var e = md.GetEventDefinition(eh);
            var a = e.GetAccessors();
            Emit("event", owner, Str(e.Name), names.Type(e.Type),
                new[] { a.Adder, a.Remover, a.Raiser }.Concat(a.Others).Where(x => !x.IsNil).Select(x => Token(x)));
        }
        foreach (var mh in t.GetMethods())
        {
            var m = md.GetMethodDefinition(mh);
            var signature = Signatures.Method(m.DecodeSignature(names, 0));
            var boundary = "IL";
            var import = "";
            if (m.Attributes.HasFlag(MethodAttributes.PinvokeImpl))
            {
                var target = m.GetImport();
                var lib = Str(md.GetModuleReference(target.Module).Name);
                import = lib + "!" + Str(target.Name);
                boundary = lib == "QCall" ? "QCall" : "PInvoke";
            }
            else if (m.ImplAttributes.HasFlag(MethodImplAttributes.InternalCall)) boundary = "InternalCall";
            else if (m.Attributes.HasFlag(MethodAttributes.Abstract)) boundary = "Abstract";
            else if (m.RelativeVirtualAddress == 0) boundary = "NoBody";
            bool intrinsic = m.GetCustomAttributes().Any(h =>
            {
                var ctor = md.GetCustomAttribute(h).Constructor;
                var type = ctor.Kind == HandleKind.MethodDefinition
                    ? (EntityHandle)md.GetMethodDefinition((MethodDefinitionHandle)ctor).GetDeclaringType()
                    : md.GetMemberReference((MemberReferenceHandle)ctor).Parent;
                return names.Type(type).EndsWith("]System.Runtime.CompilerServices.IntrinsicAttribute",
                    StringComparison.Ordinal);
            });
            var il = m.RelativeVirtualAddress == 0 ? null : pe.GetMethodBody(m.RelativeVirtualAddress).GetILBytes();
            Emit("method", owner, Str(m.Name), signature, Token(mh), boundary, import, intrinsic,
                il?.Length ?? 0, m.Attributes.HasFlag(MethodAttributes.Static));
            if (il == null) continue;
            for (int pos = 0; pos < il.Length;)
            {
                int offset = pos;
                int code = il[pos++];
                if (code == 254) code = 0xfe00 + il[pos++];
                var op = codes[code];
                if (op.OperandType == OperandType.InlineMethod)
                {
                    var raw = MetadataTokens.EntityHandle(BitConverter.ToInt32(il, pos));
                    var callee = raw;
                    var instance = "";
                    if (raw.Kind == HandleKind.MethodSpecification)
                    {
                        var spec = md.GetMethodSpecification((MethodSpecificationHandle)raw);
                        instance = string.Join(",", spec.DecodeSignature(names, 0));
                        callee = spec.Method;
                    }
                    if (callee.Kind == HandleKind.MethodDefinition)
                        Emit("edge", offset, op.Name!, Token(raw), instance, Token(callee));
                    else
                    {
                        var r = md.GetMemberReference((MemberReferenceHandle)callee);
                        var parent = r.Parent.Kind == HandleKind.MethodDefinition ? "" : names.Type(r.Parent);
                        Emit("edge", offset, op.Name!, Token(raw), instance, parent, Str(r.Name),
                            Signatures.Method(r.DecodeMethodSignature(names, 0)));
                    }
                }
                else if (code == 0x29) Emit("edge", offset, "calli", BitConverter.ToInt32(il, pos).ToString("X8"), "", "");
                pos += op.OperandType switch
                {
                    OperandType.InlineNone => 0,
                    OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                    OperandType.InlineVar => 2,
                    OperandType.InlineI8 or OperandType.InlineR => 8,
                    OperandType.InlineSwitch => checked(4 + 4 * BitConverter.ToInt32(il, pos)),
                    _ => 4
                };
                if (pos > il.Length) throw new InvalidDataException("Truncated IL");
            }
        }
    }
}
