using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class Sites
{
    public static void Write(byte[] image)
    {
        using var reader = new PEReader(new MemoryStream(image));
        var metadata = reader.GetMetadataReader();
        var operands = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
            .Select(field => (OpCode)field.GetValue(null)!)
            .ToDictionary(op => (ushort)op.Value, op => op.OperandType);
        using var sites = new StreamWriter("sites.tsv");
        foreach (var handle in metadata.MethodDefinitions)
        {
            var method = metadata.GetMethodDefinition(handle);
            var definition = metadata.GetTypeDefinition(method.GetDeclaringType());
            string caller = metadata.GetString(definition.Name) + "::" + metadata.GetString(method.Name);
            var il = reader.GetMethodBody(method.RelativeVirtualAddress).GetILReader();
            while (il.RemainingBytes > 0)
            {
                int offset = il.Offset;
                ushort opcode = il.ReadByte();
                if (opcode == 0xfe) opcode = (ushort)(0xfe00 | il.ReadByte());
                if (opcode != (ushort)ILOpCode.Call)
                {
                    // Only operand shapes emitted by these small wrappers.
                    il.Offset += operands[opcode] switch
                    {
                        OperandType.InlineNone => 0,
                        OperandType.ShortInlineBrTarget or OperandType.ShortInlineI => 1,
                        OperandType.InlineI => 4,
                        _ => throw new InvalidDataException($"Unexpected instruction at {caller} IL_{offset:X4}")
                    };
                    continue;
                }
                int token = il.ReadInt32();
                var reference = metadata.GetMemberReference((MemberReferenceHandle)MetadataTokens.EntityHandle(token));
                var owner = metadata.GetTypeReference((TypeReferenceHandle)reference.Parent);
                var assembly = metadata.GetAssemblyReference((AssemblyReferenceHandle)owner.ResolutionScope);
                if (metadata.GetString(assembly.Name) != "System.Runtime" ||
                    assembly.Version != new Version(10, 0, 0, 0) || assembly.Flags != 0 ||
                    !assembly.Culture.IsNil ||
                    Convert.ToHexString(metadata.GetBlobBytes(assembly.PublicKeyOrToken)) != "B03F5F7F11D50A3A")
                    throw new InvalidDataException("Unexpected operator AssemblyRef");
                string type = metadata.GetString(owner.Namespace) + "." + metadata.GetString(owner.Name);
                string name = metadata.GetString(reference.Name);
                string signature = Convert.ToHexString(metadata.GetBlobBytes(reference.Signature));
                sites.WriteLine($"{caller}\tIL_{offset:X4}\t{opcode:X2}\t{token:X8}\t{caller}\t" +
                                $"{MetadataTokens.GetToken(handle):X8}\t{type}\t{name}\t{signature}");
                if (caller is "NativeOps::Addition" or "NativeOps::UFrom32" or
                    "NativeOps::NarrowOverflow" or "NativeOps::UNarrowOverflow")
                {
                    // Flip only the signedness of the final argument in the
                    // MemberRef blob. Its normalized stack width is unchanged.
                    int blob = reader.PEHeaders.MetadataStartOffset +
                               metadata.GetHeapMetadataOffset(HeapIndex.Blob) +
                               MetadataTokens.GetHeapOffset(reference.Signature);
                    int length = image[blob];
                    if (length >= 0x80 || Convert.ToHexString(image, blob + 1, length) != signature ||
                        image[blob + length] is not (8 or 9 or 0x18 or 0x19))
                        throw new InvalidDataException("Unexpected operator signature encoding");
                    byte[] rejected = (byte[])image.Clone();
                    rejected[blob + length] ^= 1;
                    File.WriteAllBytes("bad-" + metadata.GetString(method.Name) + ".dll", rejected);
                }
            }
        }
    }
}
