// C# 14 prefers the ReadOnlySpan<T> overload even for a Span<T>
// expression. The second caller keeps only writable cases. Bind its first
// parameter to Span<!!0> and remove the now redundant implicit conversion.
// Microsoft .NET must resolve and execute the amended image independently.
namespace OrderFixture {
    using System.IO;
    using System.Linq;
    using System.Reflection;
    using System.Reflection.Metadata;
    using System.Reflection.Metadata.Ecma335;
    using System.Reflection.PortableExecutable;
    using System.Collections.Generic;

    internal static class Emitter {
        static void Require(bool ok) {
            if (!ok) throw new InvalidDataException("unexpected writable caller metadata");
        }

        static int Code(MetadataReader reader, string name) {
            TypeReferenceHandle handle = reader.TypeReferences.Single(h => {
                var type = reader.GetTypeReference(h);
                return reader.GetString(type.Namespace) == "System" && reader.GetString(type.Name) == name;
            });
            return (MetadataTokens.GetRowNumber(handle) << 2) | 1;
        }

        internal static void Emit(string destination) {
            byte[] data = File.ReadAllBytes(typeof(Entry).Assembly.Location);
            using var stream = new MemoryStream(data);
            using var pe = new PEReader(stream);
            var reader = pe.GetMetadataReader();
            int read = Code(reader, "ReadOnlySpan`1"), write = Code(reader, "Span`1");
            Require(read < 0x80 && write < 0x80);
            var signatures = new HashSet<int>();
            int heap = pe.PEHeaders.MetadataStartOffset + reader.GetHeapMetadataOffset(HeapIndex.Blob);
            foreach (var method in typeof(Entry).GetMethods(BindingFlags.Public | BindingFlags.Static)) {
                if (!method.Name.Contains("Write")) continue;
                var body = method.GetMethodBody()!.GetILAsByteArray()!;
                int start = data.AsSpan().IndexOf(body);
                Require(start >= 0 && start == data.AsSpan().LastIndexOf(body));
                int conversion = -1, target = -1;
                for (int i=0; i+4<body.Length; ++i) {
                    if (body[i] != 0x28) continue;
                    int token = BitConverter.ToInt32(body, i+1);
                    if (body[i+4] == 0x0A) {
                        var called = method.Module.ResolveMethod(token)!;
                        if (called.Name == "op_Implicit" && called.DeclaringType!.IsGenericType &&
                            called.DeclaringType.GetGenericTypeDefinition() == typeof(Span<>))
                            conversion = i;
                    } else if (body[i+4] == 0x2B) {
                        var called = method.Module.ResolveMethod(token)!;
                        if (called.DeclaringType != typeof(MemoryExtensions)) continue;
                        Require(target < 0 && conversion >= 0);
                        target = i;
                        var spec = reader.GetMethodSpecification((MethodSpecificationHandle)MetadataTokens.Handle(token));
                        var member = reader.GetMemberReference((MemberReferenceHandle)spec.Method);
                        var signature = reader.GetBlobBytes(member.Signature);
                        Require(signature.Length > 7 && signature.Length < 128 &&
                                signature[0] == 0x10 && signature[1] == 1 && signature[2] == 2 &&
                                signature[4] == 0x15 && signature[5] == 0x11 && signature[6] == read);
                        int blob = heap + MetadataTokens.GetHeapOffset(member.Signature);
                        Require(data[blob] == signature.Length && data[blob+7] == read);
                        signatures.Add(blob+7);
                    }
                }
                Require(target > conversion && conversion >= 0);
                Array.Clear(data, start + conversion, 5);
            }
            Require(signatures.Count > 0);
            foreach (int offset in signatures) data[offset] = (byte)write;
            File.WriteAllBytes(destination, data);
        }
    }
}
