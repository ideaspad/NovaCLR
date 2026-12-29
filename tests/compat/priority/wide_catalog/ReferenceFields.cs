using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;

// Walk the reference Constant table and verify each selected value with the
// runtime. A forwarded type keeps its reference assembly identity in the TSV.
internal static class ReferenceFields
{
    internal static void WriteManifest(string pack, string output)
    {
        var rows = new SortedDictionary<string, string>(StringComparer.Ordinal);
        foreach (string file in Directory.EnumerateFiles(pack, "*.dll"))
        {
            using var stream = File.OpenRead(file);
            using var pe = new PEReader(stream);
            var reader = pe.GetMetadataReader();
            var identity = reader.GetAssemblyDefinition().GetAssemblyName();
            for (int i = 1; i <= reader.GetTableRowCount(TableIndex.Constant); ++i)
            {
                var constant = reader.GetConstant(MetadataTokens.ConstantHandle(i));
                if (constant.Parent.Kind != HandleKind.FieldDefinition ||
                    constant.TypeCode is not (ConstantTypeCode.Int64 or ConstantTypeCode.UInt64))
                    continue;
                var field = reader.GetFieldDefinition((FieldDefinitionHandle)constant.Parent);
                const FieldAttributes required = FieldAttributes.Public | FieldAttributes.Static | FieldAttributes.Literal;
                if ((field.Attributes & (FieldAttributes.FieldAccessMask | required)) != required)
                    continue;
                string? owner = PublicName(reader, field.GetDeclaringType());
                if (owner == null) continue;

                string name = reader.GetString(field.Name);
                string key = $"{identity.FullName}\t{owner}\t{name}";
                var type = Assembly.Load(identity).GetType(owner, throwOnError: true)!;
                var live = type.GetField(name, BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
                bool signed = constant.TypeCode == ConstantTypeCode.Int64;
                var primitive = signed ? typeof(long) : typeof(ulong);
                if (live == null || !live.IsLiteral || !type.IsVisible ||
                    live.FieldType != (type.IsEnum ? type : primitive) ||
                    (type.IsEnum && Enum.GetUnderlyingType(type) != primitive))
                    throw new InvalidDataException("Reference and runtime field types disagree: " + key);

                object value = live.GetRawConstantValue()!;
                var bytes = reader.GetBlobBytes(constant.Value);
                if (value.GetType() != primitive || bytes.Length != 8)
                    throw new InvalidDataException("Invalid 64-bit literal: " + key);
                ulong bits = signed ? unchecked((ulong)(long)value) : (ulong)value;
                if (bits != BinaryPrimitives.ReadUInt64LittleEndian(bytes))
                    throw new InvalidDataException("Reference and runtime field values disagree: " + key);
                string kind = primitive.Name + (type.IsEnum ? "Enum" : "");
                rows.Add(key, kind + "\t" + bits.ToString(CultureInfo.InvariantCulture));
            }
        }
        if (rows.Count != 69) throw new InvalidDataException($"Unexpected number of 64-bit literals: {rows.Count}");
        using var writer = new StreamWriter(output, false, new UTF8Encoding(false)) { NewLine = "\n" };
        foreach (var (key, payload) in rows) writer.WriteLine(key + "\t" + payload);
    }

    private static string? PublicName(MetadataReader reader, TypeDefinitionHandle handle)
    {
        var type = reader.GetTypeDefinition(handle);
        string name = reader.GetString(type.Name);
        var visibility = type.Attributes & TypeAttributes.VisibilityMask;
        if (type.IsNested)
        {
            if (visibility != TypeAttributes.NestedPublic) return null;
            var parent = PublicName(reader, type.GetDeclaringType());
            return parent == null ? null : parent + "+" + name;
        }
        if (visibility != TypeAttributes.Public) return null;
        return type.Namespace.IsNil ? name : reader.GetString(type.Namespace) + "." + name;
    }
}
