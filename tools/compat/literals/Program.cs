using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 8) throw new ArgumentException("Expected references, scalar output, pack digest, text, enum, wide, integral and primitive outputs");
var owners = new List<Owner>();
var textOwners = new List<TextOwner>();
var enumOwners = new List<EnumOwner>();
var wideOwners = new List<WideOwner>();
var integralFields = new List<IntegralField>();
var primitives = new List<PrimitiveField>();
int publicCount = 0;
foreach (string file in Directory.EnumerateFiles(args[0], "*.dll").Order(StringComparer.Ordinal))
{
    using var stream = File.OpenRead(file);
    using var pe = new PEReader(stream);
    var md = pe.GetMetadataReader();
    var identity = md.GetAssemblyDefinition().GetAssemblyName();
    string assembly = identity.FullName + ", Flags=0";
    string TypeName(TypeDefinitionHandle handle)
    {
        var def = md.GetTypeDefinition(handle);
        string name = md.GetString(def.Name);
        if (def.IsNested) return TypeName(def.GetDeclaringType()) + "+" + name;
        return def.Namespace.IsNil ? name : md.GetString(def.Namespace) + "." + name;
    }

    bool Public(TypeDefinitionHandle handle)
    {
        var def = md.GetTypeDefinition(handle);
        return (def.Attributes & TypeAttributes.VisibilityMask) switch
        {
            TypeAttributes.Public => !def.IsNested,
            TypeAttributes.NestedPublic => Public(def.GetDeclaringType()),
            _ => false
        };
    }

    ConstantTypeCode EnumType(TypeDefinition def)
    {
        // System.Runtime defines System.Enum itself. Other reference
        // assemblies refer to that base through a TypeRef.
        if (def.BaseType.IsNil) return default;
        if (def.BaseType.Kind == HandleKind.TypeDefinition)
        {
            if (TypeName((TypeDefinitionHandle)def.BaseType) != "System.Enum") return default;
        }
        else if (def.BaseType.Kind == HandleKind.TypeReference)
        {
            var parent = md.GetTypeReference((TypeReferenceHandle)def.BaseType);
            if (md.GetString(parent.Name) != "Enum" || md.GetString(parent.Namespace) != "System") return default;
        }
        else return default;
        var storage = def.GetFields().Select(md.GetFieldDefinition)
            .Single(f => !f.Attributes.HasFlag(FieldAttributes.Static));
        if (md.GetString(storage.Name) != "value__") throw new InvalidDataException("enum storage");
        var signature = md.GetBlobBytes(storage.Signature);
        if (signature.Length != 2 || signature[0] != 6) throw new InvalidDataException("enum signature");
        return (ConstantTypeCode)signature[1];
    }

    foreach (var handle in md.TypeDefinitions)
    {
        if (!Public(handle)) continue;
        var def = md.GetTypeDefinition(handle);
        var code = EnumType(def);
        bool isEnum = code != default;
        var wide = new SortedDictionary<string, ulong>(StringComparer.Ordinal);
        ConstantTypeCode wideKind = default;
        var fields = new SortedDictionary<string, uint>(StringComparer.Ordinal);
        var strings = new SortedDictionary<string, string?>(StringComparer.Ordinal);
        foreach (var row in def.GetFields())
        {
            var f = md.GetFieldDefinition(row);
            const FieldAttributes needed = FieldAttributes.Public | FieldAttributes.Literal | FieldAttributes.Static;
            if ((f.Attributes & (FieldAttributes.FieldAccessMask | needed)) != needed) continue;
            ++publicCount;
            // The catalog stores these common attributes once. Require a
            // per-field representation before accepting any other flags.
            if (f.Attributes != (needed | FieldAttributes.HasDefault))
                throw new InvalidDataException("unexpected literal flags " + TypeName(handle));
            var sig = md.GetBlobReader(f.Signature);
            if (sig.ReadByte() != 6) throw new InvalidDataException("missing FIELD");
            byte tag = sig.ReadByte();
            if (tag == 0x0e)
            {
                var literal = md.GetConstant(f.GetDefaultValue());
                var units = md.GetBlobBytes(literal.Value);
                if (isEnum || sig.RemainingBytes != 0 || literal.Parent != row)
                    throw new InvalidDataException("invalid String field");
                string? text;
                if (literal.TypeCode == ConstantTypeCode.NullReference)
                {
                    if (units.Length != 4 || BinaryPrimitives.ReadUInt32LittleEndian(units) != 0)
                        throw new InvalidDataException("invalid null reference");
                    text = null;
                }
                else
                {
                    if (literal.TypeCode != ConstantTypeCode.String || units.Length % 2 != 0)
                        throw new InvalidDataException("invalid String constant");
                    // Preserve UTF-16 units exactly, including NUL and unpaired surrogates.
                    var chars = new char[units.Length / 2];
                    for (int i = 0; i < chars.Length; ++i)
                        chars[i] = (char)BinaryPrimitives.ReadUInt16LittleEndian(units.AsSpan(2 * i));
                    text = new string(chars);
                }
                strings.Add(md.GetString(f.Name), text);
                continue;
            }
            var expected = (ConstantTypeCode)tag;
            string enumName = "";
            if (tag == 0x11)
            {
                // A constant may name a different enum in the same assembly.
                var type = sig.ReadTypeHandle();
                if (type.Kind != HandleKind.TypeDefinition || !Public((TypeDefinitionHandle)type))
                    throw new InvalidDataException("unresolved literal type " + TypeName(handle));
                var declared = (TypeDefinitionHandle)type;
                expected = EnumType(md.GetTypeDefinition(declared));
                if (expected == default || (isEnum && declared != handle))
                    throw new InvalidDataException("enum literal type mismatch " + TypeName(handle));
                if (!isEnum) enumName = TypeName(declared);
            }
            else if (isEnum || tag is < 2 or > 13)
                throw new InvalidDataException($"unexpected FIELD 0x{tag:x2} in {TypeName(handle)}");
            if (sig.RemainingBytes != 0) throw new InvalidDataException("extra signature data");
            var constant = md.GetConstant(f.GetDefaultValue());
            var data = md.GetBlobBytes(constant.Value);
            if (constant.Parent != row || constant.TypeCode != expected)
                throw new InvalidDataException("constant type mismatch " + TypeName(handle));
            if (!isEnum && expected is ConstantTypeCode.Single or ConstantTypeCode.Double)
            {
                // Preserve every IEEE bit, including NaN payloads and signed zero.
                ulong raw = (expected, data.Length) switch
                {
                    (ConstantTypeCode.Single, 4) => BinaryPrimitives.ReadUInt32LittleEndian(data),
                    (ConstantTypeCode.Double, 8) => BinaryPrimitives.ReadUInt64LittleEndian(data),
                    _ => throw new InvalidDataException("invalid floating literal " + TypeName(handle))
                };
                primitives.Add(new PrimitiveField(assembly, TypeName(handle), md.GetString(f.Name), expected, raw));
                continue;
            }
            if (expected is ConstantTypeCode.Int64 or ConstantTypeCode.UInt64)
            {
                // Keep all bits and store signedness separately. The FIELD signature
                // of a primitive literal differs from an enum with the same storage.
                if (data.Length != 8 || (wideKind != default && wideKind != expected))
                    throw new InvalidDataException("invalid or mixed 64-bit literals " + TypeName(handle));
                wideKind = expected;
                wide.Add(md.GetString(f.Name), BinaryPrimitives.ReadUInt64LittleEndian(data));
                continue;
            }
            uint bits = (expected, data.Length) switch
            {
                (ConstantTypeCode.Boolean, 1) when data[0] <= 1 => data[0],
                (ConstantTypeCode.SByte, 1) => unchecked((uint)(sbyte)data[0]),
                (ConstantTypeCode.Byte, 1) => data[0],
                (ConstantTypeCode.Int16, 2) => unchecked((uint)BinaryPrimitives.ReadInt16LittleEndian(data)),
                (ConstantTypeCode.UInt16 or ConstantTypeCode.Char, 2) => BinaryPrimitives.ReadUInt16LittleEndian(data),
                (ConstantTypeCode.Int32 or ConstantTypeCode.UInt32, 4) => BinaryPrimitives.ReadUInt32LittleEndian(data),
                _ => throw new InvalidDataException("invalid scalar payload " + TypeName(handle))
            };
            if (enumName.Length != 0)
            {
                primitives.Add(new PrimitiveField(assembly, TypeName(handle), md.GetString(f.Name), expected, bits, enumName));
                continue;
            }
            if (!isEnum && expected is ConstantTypeCode.Int32 or ConstantTypeCode.UInt32)
            {
                integralFields.Add(new IntegralField(assembly, TypeName(handle), md.GetString(f.Name), expected, bits));
                continue;
            }
            if (!isEnum && expected != ConstantTypeCode.Char)
            {
                primitives.Add(new PrimitiveField(assembly, TypeName(handle), md.GetString(f.Name), expected, bits));
                continue;
            }
            fields.Add(md.GetString(f.Name), bits);
        }
        if (wide.Count > 0)
        {
            if (strings.Count != 0 || fields.Count != 0)
                throw new InvalidDataException("mixed 64-bit owner " + TypeName(handle));
            wideOwners.Add(new WideOwner(assembly, TypeName(handle), wideKind, isEnum, wide));
        }
        if (strings.Count > 0) textOwners.Add(new TextOwner(assembly, TypeName(handle), strings));
        if (fields.Count == 0) continue;
        if (isEnum && code != ConstantTypeCode.Int32)
            enumOwners.Add(new EnumOwner(assembly, TypeName(handle), code, fields));
        else
            owners.Add(new Owner(assembly, TypeName(handle), isEnum, fields));
    }
}

string Quote(string text)
{
    if (text.Any(c => c < ' ' || c > '~' || c is '"' or '\\'))
        throw new InvalidDataException("unsafe C++ literal " + text);
    return "\"" + text + "\"";
}
var ordered = owners.OrderBy(o => o.Assembly, StringComparer.Ordinal)
    .ThenBy(o => o.Name, StringComparer.Ordinal).ToArray();
if (ordered.Select(o => (o.Assembly, o.Name)).Distinct().Count() != ordered.Length)
    throw new InvalidDataException("duplicate owner");
var assemblies = ordered.Select(o => o.Assembly).Distinct().Order(StringComparer.Ordinal).ToList();
using var output = new StreamWriter(args[1], false, new UTF8Encoding(false)) { NewLine = "\n" };
output.WriteLine("// Generated by tools/compat/literals/run.py from Microsoft.NETCore.App.Ref 10.0.14.");
output.WriteLine("// Public metadata only. See tools/compat/literals/README.txt for provenance and scope.");
output.WriteLine("// Reference set SHA-256 " + args[2]);
output.WriteLine("constexpr std::string_view assemblies[] = {");
foreach (string assembly in assemblies) output.WriteLine($"    {Quote(assembly)},");
output.WriteLine("};");
output.WriteLine("constexpr CatalogOwner owners[] = {");
int offset = 0;
foreach (var owner in ordered)
{
    string kind = owner.Enum ? "Int32Enum" : "Character";
    output.WriteLine($"    {{{assemblies.IndexOf(owner.Assembly)}, {Quote(owner.Name)}, LiteralKind::{kind}, {offset}, {owner.Fields.Count}}},");
    offset += owner.Fields.Count;
}
output.WriteLine("};");
output.WriteLine("constexpr CatalogValue values[] = {");
foreach (var owner in ordered)
{
    output.WriteLine("    // " + owner.Name);
    foreach (var (name, bits) in owner.Fields) output.WriteLine($"    {{{Quote(name)}, 0x{bits:x8}u}},");
}
output.WriteLine("};");
int enums = ordered.Where(o => o.Enum).Sum(o => o.Fields.Count);
Console.WriteLine($"assemblies={assemblies.Count} owners={ordered.Length} enum_i4={enums} char={offset - enums} fields={offset}");

// The scalar include remains byte-for-byte stable across text catalog changes.
var textOrder = textOwners.OrderBy(o => o.Assembly, StringComparer.Ordinal)
    .ThenBy(o => o.Name, StringComparer.Ordinal).ToArray();
if (textOrder.Select(o => (o.Assembly, o.Name)).Distinct().Count() != textOrder.Length)
    throw new InvalidDataException("duplicate string owner");
var textAssemblies = textOrder.Select(o => o.Assembly).Distinct().Order(StringComparer.Ordinal).ToList();
using var textOutput = new StreamWriter(args[3], false, new UTF8Encoding(false)) { NewLine = "\n" };
textOutput.WriteLine("// Generated by tools/compat/literals/run.py from Microsoft.NETCore.App.Ref 10.0.14.");
textOutput.WriteLine("// Public String constant metadata. See tools/compat/literals/README.txt.");
textOutput.WriteLine("// Reference set SHA-256 " + args[2]);
textOutput.WriteLine("constexpr std::string_view text_assemblies[] = {");
foreach (string assembly in textAssemblies) textOutput.WriteLine($"    {Quote(assembly)},");
textOutput.WriteLine("};");
textOutput.WriteLine("constexpr CatalogOwner text_owners[] = {");
int textCount = 0, nullCount = 0;
foreach (var owner in textOrder)
{
    textOutput.WriteLine($"    {{{textAssemblies.IndexOf(owner.Assembly)}, {Quote(owner.Name)}, LiteralKind::String, {textCount}, {owner.Fields.Count}}},");
    textCount += owner.Fields.Count;
}
textOutput.WriteLine("};");
textOutput.WriteLine("constexpr CatalogText text_values[] = {");
foreach (var owner in textOrder)
{
    textOutput.WriteLine("    // " + owner.Name);
    foreach (var (name, value) in owner.Fields)
    {
        if (value == null)
        {
            textOutput.WriteLine($"    {{{Quote(name)}, LiteralKind::Null, {{}}}},");
            ++nullCount;
            continue;
        }
        string escaped = string.Concat(value.Select(unit => $"\\x{(int)unit:x4}"));
        textOutput.WriteLine($"    {{{Quote(name)}, LiteralKind::String, {{u\"{escaped}\", {value.Length}}}}},");
    }
}
textOutput.WriteLine("};");
Console.WriteLine($"text_assemblies={textAssemblies.Count} text_owners={textOrder.Length} strings={textCount - nullCount} null={nullCount}");

// Write the extra storage kinds separately to keep existing fixtures and
// their pinned scalar and text inventories reproducible.
var enumOrder = enumOwners.OrderBy(o => o.Assembly, StringComparer.Ordinal)
    .ThenBy(o => o.Name, StringComparer.Ordinal).ToArray();
var scalarNames = ordered.Select(o => (o.Assembly, o.Name)).ToHashSet();
if (enumOrder.Any(o => !scalarNames.Add((o.Assembly, o.Name))))
    throw new InvalidDataException("duplicate enum owner");
var enumAssemblies = enumOrder.Select(o => o.Assembly).Distinct().Order(StringComparer.Ordinal).ToList();
using var enumOutput = new StreamWriter(args[4], false, new UTF8Encoding(false)) { NewLine = "\n" };
enumOutput.WriteLine("// Generated by tools/compat/literals/run.py from Microsoft.NETCore.App.Ref 10.0.14.");
enumOutput.WriteLine("// Public enum constant metadata. See tools/compat/literals/README.txt.");
enumOutput.WriteLine("// Reference set SHA-256 " + args[2]);
enumOutput.WriteLine("constexpr std::string_view enum_assemblies[] = {");
foreach (string assembly in enumAssemblies) enumOutput.WriteLine($"    {Quote(assembly)},");
enumOutput.WriteLine("};");
enumOutput.WriteLine("constexpr CatalogOwner enum_owners[] = {");
int enumCount = 0;
foreach (var owner in enumOrder)
{
    enumOutput.WriteLine($"    {{{enumAssemblies.IndexOf(owner.Assembly)}, {Quote(owner.Name)}, LiteralKind::{owner.Code}Enum, {enumCount}, {owner.Fields.Count}}},");
    enumCount += owner.Fields.Count;
}
enumOutput.WriteLine("};");
enumOutput.WriteLine("constexpr CatalogValue enum_values[] = {");
foreach (var owner in enumOrder)
{
    enumOutput.WriteLine("    // " + owner.Name);
    foreach (var (name, bits) in owner.Fields) enumOutput.WriteLine($"    {{{Quote(name)}, 0x{bits:x}u}},");
}
enumOutput.WriteLine("};");
Console.WriteLine($"enum_assemblies={enumAssemblies.Count} enum_owners={enumOrder.Length} extra_fields={enumCount}");

var wideOrder = wideOwners.OrderBy(o => o.Assembly, StringComparer.Ordinal)
    .ThenBy(o => o.Name, StringComparer.Ordinal).ToArray();
if (wideOrder.Any(o => !scalarNames.Add((o.Assembly, o.Name))))
    throw new InvalidDataException("duplicate 64-bit owner");
var wideAssemblies = wideOrder.Select(o => o.Assembly).Distinct().Order(StringComparer.Ordinal).ToList();
using var wideOutput = new StreamWriter(args[5], false, new UTF8Encoding(false)) { NewLine = "\n" };
wideOutput.WriteLine("// Generated by tools/compat/literals/run.py from Microsoft.NETCore.App.Ref 10.0.14.");
wideOutput.WriteLine("// Public 64-bit literal metadata. See tools/compat/literals/README.txt.");
wideOutput.WriteLine("// Reference set SHA-256 " + args[2]);
wideOutput.WriteLine("constexpr std::string_view wide_assemblies[] = {");
foreach (string assembly in wideAssemblies) wideOutput.WriteLine($"    {Quote(assembly)},");
wideOutput.WriteLine("};");
wideOutput.WriteLine("constexpr CatalogOwner wide_owners[] = {");
int wideCount = 0;
foreach (var owner in wideOrder)
{
    var kind = owner.Code.ToString() + (owner.Enum ? "Enum" : "");
    wideOutput.WriteLine($"    {{{wideAssemblies.IndexOf(owner.Assembly)}, {Quote(owner.Name)}, LiteralKind::{kind}, {wideCount}, {owner.Fields.Count}}},");
    wideCount += owner.Fields.Count;
}
wideOutput.WriteLine("};");
wideOutput.WriteLine("constexpr CatalogValue wide_values[] = {");
foreach (var owner in wideOrder)
{
    wideOutput.WriteLine("    // " + owner.Name);
    foreach (var (name, bits) in owner.Fields) wideOutput.WriteLine($"    {{{Quote(name)}, 0x{bits:x16}ull}},");
}
wideOutput.WriteLine("};");
Console.WriteLine($"wide_assemblies={wideAssemblies.Count} wide_owners={wideOrder.Length} wide_fields={wideCount}");

// Keep primitive Int32 and UInt32 distinct from enums, and permit a type
// to contain fields with other signatures in the existing catalogs.
var integrals = integralFields.OrderBy(f => f.Assembly, StringComparer.Ordinal)
    .ThenBy(f => f.Owner, StringComparer.Ordinal).ThenBy(f => f.Name, StringComparer.Ordinal).ToArray();
if (integrals.Select(f => (f.Assembly, f.Owner, f.Name)).Distinct().Count() != integrals.Length)
    throw new InvalidDataException("duplicate integral field");
using var integralOutput = new StreamWriter(args[6], false, new UTF8Encoding(false)) { NewLine = "\n" };
integralOutput.WriteLine("// Generated by tools/compat/literals/run.py from Microsoft.NETCore.App.Ref 10.0.14.");
integralOutput.WriteLine("// Primitive Int32 and UInt32 literals. See tools/compat/literals/README.txt.");
integralOutput.WriteLine("// Reference set SHA-256 " + args[2]);
integralOutput.WriteLine("constexpr IntegralField integral_fields[] = {");
foreach (var f in integrals)
    integralOutput.WriteLine($"    {{{Quote(f.Assembly)}, {Quote(f.Owner)}, {Quote(f.Name)}, LiteralKind::{f.Code}, 0x{f.Bits:x8}u}},");
integralOutput.WriteLine("};");
Console.WriteLine($"primitive_i4={integrals.Length}");

var primitiveOrder = primitives.OrderBy(f => f.Assembly, StringComparer.Ordinal)
    .ThenBy(f => f.Owner, StringComparer.Ordinal).ThenBy(f => f.Name, StringComparer.Ordinal).ToArray();
if (primitiveOrder.Select(f => (f.Assembly, f.Owner, f.Name)).Distinct().Count() != primitiveOrder.Length)
    throw new InvalidDataException("duplicate primitive field");
using var primitiveOutput = new StreamWriter(args[7], false, new UTF8Encoding(false)) { NewLine = "\n" };
primitiveOutput.WriteLine("// Generated by tools/compat/literals/run.py from Microsoft.NETCore.App.Ref 10.0.14.");
primitiveOutput.WriteLine("// Narrow integers, floating literals and enum-valued fields. See tools/compat/literals/README.txt.");
primitiveOutput.WriteLine("// Reference set SHA-256 " + args[2]);
primitiveOutput.WriteLine("constexpr PrimitiveField primitive_fields[] = {");
foreach (var f in primitiveOrder)
{
    string kind = f.Code.ToString() + (f.EnumName.Length == 0 ? "" : "Enum");
    string target = f.EnumName.Length == 0 ? "" : ", " + Quote(f.EnumName);
    primitiveOutput.WriteLine($"    {{{Quote(f.Assembly)}, {Quote(f.Owner)}, {Quote(f.Name)}, LiteralKind::{kind}, 0x{f.Bits:x16}ull{target}}},");
}
primitiveOutput.WriteLine("};");
foreach (var group in primitiveOrder.GroupBy(f => f.Code))
    Console.WriteLine($"primitive_{group.Key}={group.Count()}");
Console.WriteLine($"primitive_fields={primitiveOrder.Length} total_public_literals={publicCount}");

record PrimitiveField(string Assembly, string Owner, string Name, ConstantTypeCode Code, ulong Bits, string EnumName = "");
record IntegralField(string Assembly, string Owner, string Name, ConstantTypeCode Code, uint Bits);
record WideOwner(string Assembly, string Name, ConstantTypeCode Code, bool Enum, SortedDictionary<string, ulong> Fields);
record EnumOwner(string Assembly, string Name, ConstantTypeCode Code, SortedDictionary<string, uint> Fields);
record TextOwner(string Assembly, string Name, SortedDictionary<string, string?> Fields);
record Owner(string Assembly, string Name, bool Enum, SortedDictionary<string, uint> Fields);
