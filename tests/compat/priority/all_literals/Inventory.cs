using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Text;

record Literal(string Library, string Owner, string Name, string Primitive, string EnumType, int Attributes, byte[] Bytes)
{
    public bool Enum => EnumType.Length > 0;
    public string Key => $"{Library}\t{Owner}\t{Name}";
    public string Row => $"{Key}\t{Primitive}\t{EnumType}\t{Attributes}\t{Convert.ToHexString(Bytes)}";

    // Walk public declarations, not forwarding aliases, properties, or method parameter defaults.
    public static Literal[] Read(string refs)
    {
        var rows = new SortedDictionary<string, Literal>(StringComparer.Ordinal);
        foreach (var file in Directory.EnumerateFiles(refs, "*.dll"))
        {
            using var stream = File.OpenRead(file);
            using var pe = new PEReader(stream);
            var md = pe.GetMetadataReader();
            string Name(TypeDefinitionHandle handle)
            {
                var def = md.GetTypeDefinition(handle);
                var name = md.GetString(def.Name);
                if (def.IsNested)
                {
                    if ((def.Attributes & TypeAttributes.VisibilityMask) != TypeAttributes.NestedPublic) return "";
                    var parent = Name(def.GetDeclaringType());
                    return parent.Length == 0 ? "" : parent + "+" + name;
                }
                if ((def.Attributes & TypeAttributes.VisibilityMask) != TypeAttributes.Public) return "";
                return def.Namespace.IsNil ? name : md.GetString(def.Namespace) + "." + name;
            }
            var library = md.GetAssemblyDefinition().GetAssemblyName();
            foreach (var handle in md.TypeDefinitions)
            {
                string owner = Name(handle);
                if (owner.Length == 0) continue;
                foreach (var fieldHandle in md.GetTypeDefinition(handle).GetFields())
                {
                    var field = md.GetFieldDefinition(fieldHandle);
                    const FieldAttributes required = FieldAttributes.Public | FieldAttributes.Static | FieldAttributes.Literal;
                    if ((field.Attributes & (required | FieldAttributes.FieldAccessMask)) != required) continue;
                    var constant = md.GetConstant(field.GetDefaultValue());
                    var bytes = md.GetBlobBytes(constant.Value);
                    var name = md.GetString(field.Name);
                    var signature = md.GetBlobReader(field.Signature);
                    if (signature.ReadByte() != 6) throw new InvalidDataException("Invalid field signature");
                    var code = signature.ReadByte();
                    bool isEnum = code == 0x11;
                    var enumType = isEnum ? Name((TypeDefinitionHandle)signature.ReadTypeHandle()) : "";
                    if (isEnum && enumType.Length == 0) throw new InvalidDataException("Invisible enum");
                    var item = new Literal(library.FullName, owner, name, constant.TypeCode.ToString(),
                        enumType, (int)field.Attributes, bytes);
                    if (signature.RemainingBytes != 0 || constant.Parent != fieldHandle ||
                        (!isEnum && code != (constant.TypeCode == ConstantTypeCode.NullReference ? 14 : (int)constant.TypeCode)))
                        throw new InvalidDataException(item.Key);
                    rows.Add(item.Key, item);
                }
            }
        }
        return rows.Values.ToArray();
    }

    public void CheckRuntime()
    {
        var owner = Assembly.Load(Library).GetType(Owner, true)!;
        var field = owner.GetField(Name, BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)!;
        var raw = field.GetRawConstantValue();
        var boxed = field.GetValue(null);
        var primitive = Primitive == "NullReference" ? typeof(string) : Type.GetType("System." + Primitive, true)!;
        var declared = Enum ? Assembly.Load(Library).GetType(EnumType, true)! : primitive;
        if (!owner.IsVisible || (int)field.Attributes != Attributes || field.FieldType != declared ||
            (Enum && (!declared.IsEnum || System.Enum.GetUnderlyingType(declared) != primitive)) ||
            raw?.GetType() != (Primitive == "NullReference" ? null : primitive) ||
            boxed?.GetType() != (Primitive == "NullReference" ? null : field.FieldType))
            throw new InvalidDataException("Runtime field shape mismatch: " + Row);
        object? converted = Enum ? Convert.ChangeType(boxed, primitive) : boxed;
        if (!Bytes.SequenceEqual(Encode(raw)) || !Bytes.SequenceEqual(Encode(converted)))
            throw new InvalidDataException("Runtime literal payload mismatch: " + Row);
    }

    private static byte[] Encode(object? value) => value switch
    {
        null => new byte[4],
        string text => Encoding.Unicode.GetBytes(text),
        char c => BitConverter.GetBytes(c),
        byte b => [b],
        sbyte s => [unchecked((byte)s)],
        bool b => BitConverter.GetBytes(b),
        short s => BitConverter.GetBytes(s),
        ushort s => BitConverter.GetBytes(s),
        int i => BitConverter.GetBytes(i),
        uint i => BitConverter.GetBytes(i),
        long i => BitConverter.GetBytes(i),
        ulong i => BitConverter.GetBytes(i),
        float f => BitConverter.GetBytes(f),
        double d => BitConverter.GetBytes(d),
        _ => throw new InvalidDataException("Unexpected constant type")
    };
}
