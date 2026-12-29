using System;
using System.Buffers.Binary;
using System.IO;
using System.Linq;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

if (TypedCases.Build(-17) != -17 || TypedCases.Build(8) != 8 ||
    TypedCases.Choose(0) != 7 || TypedCases.Choose(1) != 9 ||
    TypedCases.Property(13) != 14 || TypedCases.Wide(-17) != -17 || TypedCases.Wide(1) != 1)
{
    throw new InvalidDataException("Unexpected legal reference result");
}

byte[] clean = File.ReadAllBytes(typeof(TypedCases).Assembly.Location);
using var stream = new MemoryStream(clean, writable: false);
using var pe = new PEReader(stream);
var metadata = pe.GetMetadataReader();

(int Token, int Header, byte[] IL) ReadMethod(string name, string owner = nameof(TypedCases))
{
    var handle = metadata.MethodDefinitions.Single(h =>
    {
        var method = metadata.GetMethodDefinition(h);
        var type = metadata.GetTypeDefinition(method.GetDeclaringType());
        return metadata.GetString(type.Name) == owner && metadata.GetString(method.Name) == name;
    });
    int rva = metadata.GetMethodDefinition(handle).RelativeVirtualAddress;
    var section = pe.PEHeaders.SectionHeaders[pe.PEHeaders.GetContainingSectionIndex(rva)];
    int header = checked(section.PointerToRawData + (rva - section.VirtualAddress));
    byte[] il = pe.GetMethodBody(rva).GetILBytes()!;
    if (il.Length >= 64 || clean[header] != (il.Length << 2 | 2) ||
        !clean.AsSpan(header + 1, il.Length).SequenceEqual(il))
    {
        throw new InvalidDataException("Expected a tiny method header");
    }
    return (MetadataTokens.GetToken(handle), header, il);
}

static void Replace(byte[] il, int offset, byte opcode, int expected, int replacement)
{
    var operand = il.AsSpan(offset + 1, 4);
    if (il[offset] != opcode || BinaryPrimitives.ReadInt32LittleEndian(operand) != expected)
    {
        throw new InvalidDataException("Review changed compiler output before mutating");
    }
    BinaryPrimitives.WriteInt32LittleEndian(operand, replacement);
}

void Emit(string id, string method, int errorOffset, byte[] il,
          string owner = nameof(TypedCases), string? entry = null)
{
    var body = ReadMethod(method, owner);
    if (il.Length > body.IL.Length || il.Length <= errorOffset || body.IL.AsSpan().SequenceEqual(il))
    {
        throw new InvalidDataException("Invalid mutation bounds");
    }
    byte[] copy = (byte[])clean.Clone();
    copy[body.Header] = checked((byte)(il.Length << 2 | 2));
    il.CopyTo(copy, body.Header + 1);
    File.WriteAllBytes(id + ".dll", copy);
    Console.WriteLine($"{id}\t{entry ?? method}\t0x{body.Token:X8} IL_{errorOffset:X4}\t{owner}.{method}");
}

int ctor = typeof(Cell).GetConstructor(Type.EmptyTypes)!.MetadataToken;
int otherCtor = typeof(Other).GetConstructor(Type.EmptyTypes)!.MetadataToken;
int reset = typeof(Cell).GetMethod(nameof(Cell.Reset))!.MetadataToken;
int field = typeof(Cell).GetField(nameof(Cell.Value))!.MetadataToken;
int otherField = typeof(Other).GetField(nameof(Other.Value))!.MetadataToken;
const string build = nameof(TypedCases.Build);
const string choose = nameof(TypedCases.Choose);

// These are method-relative instruction positions in the Release shape.
// Verify each original token, branch and instruction before writing.
var il = ReadMethod(build).IL;
Replace(il, 0, 0x73, ctor, reset);
Emit("not_ctor", build, 0, il);
il = ReadMethod(build).IL;
Replace(il, 7, 0x7d, field, otherField);
Emit("bad_store", build, 7, il);
il = ReadMethod(build).IL;
Replace(il, 12, 0x7b, field, otherField);
Emit("bad_load", build, 12, il);
il = ReadMethod(build).IL;
Emit("bad_return", build, 5, [.. il.AsSpan(0, 5), 0x2a]);

il = ReadMethod(choose).IL;
if (il[0] != 0x02 || il[1] != 0x2c || il[3] != 0x73 || il[16] != 0x2b ||
    il[18] != 0x73 || 3 + il[2] != 18 || 18 + il[17] != 30 || il[30] != 0x7b)
{
    throw new InvalidDataException("Review conditional branch layout");
}
il[2] = 1; // IL_0004 points inside the first newobj token.
Emit("bad_branch", choose, 1, il);

// Both arms carry a reference. Merge on a nop before the ldfld so a
// rejection at the field consumer cannot impersonate a failed merge.
il = [
    0x02, 0x2c, 7,
    0x73, 0, 0, 0, 0, 0x2b, 6,
    0x73, 0, 0, 0, 0, 0x00,
    0x00, 0x7b, 0, 0, 0, 0, 0x2a
];
Replace(il, 3, 0x73, 0, ctor);
Replace(il, 10, 0x73, 0, otherCtor);
Replace(il, 17, 0x7b, 0, field);
Emit("wrong_class_join", choose, 16, il);

// One predecessor has a reference, the other an i32. The join drops
// the value so a height-only verifier would incorrectly accept this.
il = [0x02, 0x2c, 7, 0x73, 0, 0, 0, 0, 0x2b, 1, 0x17, 0x26, 0x18, 0x2a];
Replace(il, 3, 0x73, 0, ctor);
Emit("value_ref_join", choose, 11, il);

// The top-level method remains valid. Report the callee's ret, not the call site.
Emit("getter_return", "get_" + nameof(Cell.Adjusted), 1, [0x02, 0x2a], nameof(Cell), nameof(TypedCases.Property));

// Anchor the address to a real FieldDef. Reject wrong-width loads, writes
// to a readonly field and malformed alignment before any invocation runs.
int wide = typeof(Cell).GetField(nameof(Cell.Wide))!.MetadataToken;
int locked = typeof(Cell).GetField(nameof(Cell.Constant))!.MetadataToken;
il = [0x7f, 0, 0, 0, 0, 0x4f, 0x69, 0x2a];
Replace(il, 0, 0x7f, 0, wide);
Emit("wide_mismatch", build, 5, il);
il = [0x7f, 0, 0, 0, 0, 0x02, 0x6a, 0x55, 0x02, 0x2a];
Replace(il, 0, 0x7f, 0, locked);
Emit("wide_readonly", build, 7, il);
il = [0x7f, 0, 0, 0, 0, 0xfe, 0x12, 3, 0x4c, 0x69, 0x2a];
Replace(il, 0, 0x7f, 0, wide);
Emit("wide_alignment", build, 5, il);
// ldarga.s cannot resolve an absent parameter or return a callee's own slot.
Emit("wide_index", "WideSlot", 0, [0x0f, 1, 0x2a], entry: nameof(TypedCases.Wide));
Emit("wide_escape", "WideSlot", 2, [0x0f, 0, 0x2a], entry: nameof(TypedCases.Wide));
