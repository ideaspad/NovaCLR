using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.Json;

// Inspect only the test assemblies built from the repository. Walk actual
// instruction boundaries so an operand containing 0x28 cannot forge a call.
if (Environment.Version != new Version(10, 0, 14))
    throw new InvalidOperationException("wrong .NET reference runtime");
FamilyCases.Probes.Run();
var operands = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)!).ToDictionary(op => (int)(ushort)op.Value, op => op.OperandType);
foreach (var file in args.Append(Assembly.GetExecutingAssembly().Location))
{
    using var pe = new PEReader(File.OpenRead(file));
    MetadataReader md = pe.GetMetadataReader();
    var names = new Signatures(md, md.GetString(md.GetAssemblyDefinition().Name));
    var suite = Directory.GetParent(file)!.Name;
    var wrappers = new HashSet<string>(StringComparer.Ordinal);
    foreach (var h in md.MethodDefinitions)
    {
        var method = md.GetMethodDefinition(h);
        string owner = names.Name(method.GetDeclaringType());
        if (suite == "family" && !owner.StartsWith("FamilyCases.", StringComparison.Ordinal))
            continue;
        if (method.RelativeVirtualAddress == 0)
            continue;
        string caller = owner + "::" + md.GetString(method.Name);
        string methodToken = $"{MetadataTokens.GetToken(h):X8}";
        if (suite == "priority")
        {
            var typeFlags = md.GetTypeDefinition(method.GetDeclaringType()).Attributes;
            string assembly = md.GetString(md.GetAssemblyDefinition().Name);
            bool nestedBase = assembly == "BaseRefs" && owner == "EnumBase+Inside";
            var expected = nestedBase ? TypeAttributes.NestedPublic : TypeAttributes.Public;
            if ((owner.EndsWith("Cases", StringComparison.Ordinal) ||
                nestedBase || (assembly == "BaseRefs" && owner == "ValueTypeBase") ||
                (owner is "NativeOps" or "NativeNull" or "ObjectRefs" or "SpanRefs" or "TupleRefs"
                    or "ValueRefs" or "TextRefs" or "MemoryRefs" or "DynamicRefs"
                    or "ExceptionRefs" or "AttributeRefs" or "BinderRefs" or "SearchRefs"
                    or "DomainRefs" or "DelegateAccess" or "DateRefs" or "DecimalRefs"
                    or "DecimalOperatorRefs" or "PlatformRefs" &&
                 owner == assembly)) &&
                (typeFlags & TypeAttributes.VisibilityMask) == expected &&
                (method.Attributes & MethodAttributes.MemberAccessMask) == MethodAttributes.Public &&
                (method.Attributes & MethodAttributes.Static) != 0)
            {
                if (Signatures.Method(method.DecodeSignature(names, 0)) !=
                    "cc=00 arity=0 required=1 (Int32)->Int32" || !wrappers.Add(caller))
                    throw new InvalidDataException("Invalid priority entry: " + caller);
                Console.WriteLine(JsonSerializer.Serialize(new {suite, caller, method = methodToken, entry = true}));
            }
        }
        if (suite == "linq_exec")
        {
            // The three OrDefault wrappers have both one- and two-argument forms.
            var wrapper = method.DecodeSignature(names, 0);
            caller += "(" + string.Join(",", wrapper.ParameterTypes) + ")";
        }
        byte[] il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes()!;
        for (int i = 0; i < il.Length;)
        {
            int offset = i;
            int op = il[i++];
            if (op == 0xFE) op = 0xFE00 + il[i++];
            int size = operands[op] switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => checked(4 + 4 * BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i))),
                _ => 4
            };
            var operand = il.AsSpan(i, size);
            i += size;
            if (op is not (0x28 or 0x6F or 0x73 or 0x7B or 0x7D) &&
                !(suite == "priority" && op is 0x7C or 0x7E or 0x7F or 0x80))
                continue;
            int operandToken = BinaryPrimitives.ReadInt32LittleEndian(operand);
            var token = MetadataTokens.EntityHandle(operandToken);
            string instantiation = "";
            void NonDeclaration(string kind)
            {
                Console.WriteLine(JsonSerializer.Serialize(new {
                    suite, caller, site = $"IL_{offset:X4}", op = $"{op:X2}",
                    token = $"{operandToken:X8}", method = methodToken, local = kind
                }));
            }
            if (token.Kind == HandleKind.MethodSpecification && suite is "array_ops" or "linq_exec" or "priority")
            {
                var spec = md.GetMethodSpecification((MethodSpecificationHandle)token);
                var arguments = spec.DecodeSignature(names, 0);
                if (suite == "priority" && spec.Method.Kind == HandleKind.MethodDefinition)
                {
                    // MethodSpec tokens can also close a method in this DLL.
                    // The trace must match the actual site, but no BCL member was used.
                    NonDeclaration("method");
                    continue;
                }
                if (suite != "priority" && (op != 0x28 || spec.Method.Kind != HandleKind.MemberReference ||
                    arguments.Length != 1 || arguments[0] != "Int32"))
                    throw new InvalidDataException("Expected a static call to a single-Int32 MethodSpec");
                instantiation = $"method<{string.Join(",", arguments)}>";
                token = spec.Method;
            }
            if (token.Kind != HandleKind.MemberReference)
                continue;
            var m = md.GetMemberReference((MemberReferenceHandle)token);
            EntityHandle declaring = m.Parent;
            if (declaring.Kind == HandleKind.MethodDefinition && suite == "priority")
            {
                // A local vararg call carries the optional parameter types on a
                // MemberRef whose parent is the method definition in this DLL.
                var target = md.GetMethodDefinition((MethodDefinitionHandle)declaring);
                var definition = target.DecodeSignature(names, 0);
                var site = m.DecodeMethodSignature(names, 0);
                if (op != 0x28 || instantiation.Length != 0 ||
                    md.GetString(m.Name) != md.GetString(target.Name) ||
                    definition.Header.CallingConvention != SignatureCallingConvention.VarArgs ||
                    definition.Header.RawValue != site.Header.RawValue ||
                    definition.ReturnType != site.ReturnType ||
                    definition.ParameterTypes.Length != site.RequiredParameterCount ||
                    !definition.ParameterTypes.SequenceEqual(site.ParameterTypes.Take(site.RequiredParameterCount)))
                    throw new InvalidDataException("Invalid local vararg reference");
                NonDeclaration("vararg");
                continue;
            }
            if (declaring.Kind == HandleKind.TypeSpecification && suite == "priority")
            {
                var spec = md.GetTypeSpecification((TypeSpecificationHandle)declaring);
                var blob = md.GetBlobReader(spec.Signature);
                byte kind = blob.ReadByte();
                if (kind == 0x14)
                {
                    // Multidimensional array constructors and Get/Set/Address
                    // are synthesized per shape, without a BCL declaration.
                    if (m.GetKind() == MemberReferenceKind.Method &&
                        md.GetString(m.Name) is ".ctor" or "Get" or "Set" or "Address")
                    {
                        _ = spec.DecodeSignature(names, 0);
                        NonDeclaration("array");
                    }
                    continue;
                }
                if (kind != 0x15 || blob.ReadByte() is not (0x11 or 0x12))
                    continue; // Only real generic declaring types have a declaration to match here.
                declaring = blob.ReadTypeHandle();
                instantiation = spec.DecodeSignature(names, 0) +
                    (instantiation.Length == 0 ? "" : " " + instantiation);
            }
            if (declaring.Kind == HandleKind.TypeSpecification && suite == "span_slice")
            {
                // The reference signatures retain !0. Record the concrete
                // receiver separately, and resolve its real TypeRef scope.
                var spec = md.GetTypeSpecification((TypeSpecificationHandle)declaring);
                var blob = md.GetBlobReader(spec.Signature);
                if (blob.ReadByte() != 0x15 || blob.ReadByte() != 0x11)
                    throw new InvalidDataException("Expected generic valuetype");
                declaring = blob.ReadTypeHandle();
                if (blob.ReadCompressedInteger() != 1 || blob.ReadByte() != 0x08 || blob.RemainingBytes != 0)
                    throw new InvalidDataException("Expected exactly one Int32 argument");
                instantiation = spec.DecodeSignature(names, 0);
            }
            if (suite == "priority" && declaring.Kind == HandleKind.TypeDefinition)
            {
                // Closed generic classes in this assembly also use MemberRef,
                // including references to their fields and constructors.
                NonDeclaration("type");
                continue;
            }
            if (declaring.Kind != HandleKind.TypeReference)
                continue;
            var type = md.GetTypeReference((TypeReferenceHandle)declaring);
            string declaredName = Signatures.Qualified(md.GetString(type.Namespace), md.GetString(type.Name));
            while (suite == "priority" && type.ResolutionScope.Kind == HandleKind.TypeReference)
            {
                type = md.GetTypeReference((TypeReferenceHandle)type.ResolutionScope);
                declaredName = Signatures.Qualified(md.GetString(type.Namespace), md.GetString(type.Name)) +
                    "+" + declaredName;
            }
            if (type.ResolutionScope.Kind != HandleKind.AssemblyReference)
                continue;
            var a = md.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
            string signature = m.GetKind() == MemberReferenceKind.Field
                ? m.DecodeFieldSignature(names, 0) : Signatures.Method(m.DecodeMethodSignature(names, 0));
            Console.WriteLine(JsonSerializer.Serialize(new {
                suite, caller, site = $"IL_{offset:X4}",
                op = $"{op:X2}", identity = a.GetAssemblyName().FullName, flags = (int)a.Flags,
                type = declaredName, token = $"{operandToken:X8}", method = methodToken,
                name = md.GetString(m.Name), signature, instantiation
            }));
        }
    }
}
