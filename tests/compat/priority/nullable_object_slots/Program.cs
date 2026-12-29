using System;
using System.Globalization;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentUICulture = CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(NullableObject).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"NullableObject\t{method.Name}\t" + string.Join("\t", values.Select(call)));
}

// Discover active signatures and call operands from the same images that
// supply the reference answers. No TypeDef or MethodDef numbers are pinned.
const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly |
                           BindingFlags.Instance | BindingFlags.Static;
using var methods = new StreamWriter("methods.tsv");
void Dump(MethodBase method)
{
    byte[] body = method.GetMethodBody().GetILAsByteArray();
    methods.WriteLine($"{method.Module.Name}\t{method.MetadataToken:X8}\t" +
                      $"{method.DeclaringType.FullName}::{method.Name}\t" +
                      $"{method.GetParameters().Length}\t{Convert.ToHexString(body)}");
}
foreach (var m in typeof(NullableObject).GetMethods(flags)) Dump(m);
foreach (var type in new[] { typeof(Cell), typeof(Cursor), typeof(Guard), typeof(Stamp<>) })
    foreach (var m in type.GetMethods(flags)) Dump(m);
foreach (var m in typeof(Nullable<>).GetMembers(flags).OfType<MethodBase>())
    if (m.Name is ".ctor" or "get_HasValue" or "get_Value" or "GetValueOrDefault" or "Equals" or "GetHashCode" or "ToString") Dump(m);
var assembly = typeof(int).Assembly;
Dump(assembly.GetType("System.ThrowHelper").GetMethod(
     "ThrowInvalidOperationException_InvalidOperation_NoValue", flags));
Dump(assembly.GetType("System.SR").GetMethod("get_InvalidOperation_NoValue", flags));

// Object.ToString and ValueType.ToString have identical bytes. Locate the
// latter by its actual RVA so a changed-IL control touches only that method.
var display = typeof(ValueType).GetMethod("ToString", flags, Type.EmptyTypes);
var core = typeof(ValueType).Module;
using var corePe = new PEReader(File.OpenRead(core.FullyQualifiedName));
var coreMetadata = corePe.GetMetadataReader();
var displayHandle = MetadataTokens.MethodDefinitionHandle(display.MetadataToken & 0x00ffffff);
int rva = coreMetadata.GetMethodDefinition(displayHandle).RelativeVirtualAddress;
var section = corePe.PEHeaders.SectionHeaders.Single(s => rva >= s.VirtualAddress &&
                                                         rva - s.VirtualAddress < s.SizeOfRawData);
int position = section.PointerToRawData + rva - section.VirtualAddress;
File.WriteAllText("display-row.tsv", $"{position}\t{display.MetadataToken:X8}\n");
using var displayMethods = new StreamWriter("display.tsv");
foreach (var type in new[] { typeof(ValueType), typeof(object), typeof(object).GetType(),
                             typeof(RuntimeTypeHandle), typeof(System.Runtime.CompilerServices.RuntimeHelpers),
                             typeof(GC), assembly.GetType("System.RuntimeType+RuntimeTypeCache") })
    foreach (var method in type.GetMethods(flags))
        if (method.Name is "ToString" or "GetType" or "GetRuntimeType" or "GetMethodTable" or
            "KeepAlive" or "ConstructName" or "GetToString")
        {
            var bytes = method.GetMethodBody()?.GetILAsByteArray() ?? Array.Empty<byte>();
            displayMethods.WriteLine($"{method.MetadataToken:X8}\t{type.FullName}::{method.Name}\t" +
                                     $"{method.GetParameters().Length}\t{Convert.ToHexString(bytes)}");
        }

var module = typeof(NullableObject).Module;
using var pe = new PEReader(File.OpenRead(module.FullyQualifiedName));
var metadata = pe.GetMetadataReader();
// Resolve the field and parameter rows of the actual loaded generic definition.
// The negative controls edit only disposable copies of this image.
int ColumnStart(TableIndex table, int token) =>
    pe.PEHeaders.MetadataStartOffset + metadata.GetTableMetadataOffset(table) +
    ((token & 0x00ffffff) - 1) * metadata.GetTableRowSize(table);
var cellField = typeof(Stamp<>).GetField(nameof(Stamp<int>.Bits), flags);
int blobWidth = metadata.GetHeapSize(HeapIndex.Blob) > ushort.MaxValue ? 4 : 2;
int FieldSignature(Type owner, string field) =>
    ColumnStart(TableIndex.Field, owner.GetField(field, flags).MetadataToken) +
    metadata.GetTableRowSize(TableIndex.Field) - blobWidth;
File.WriteAllText("layout-row.tsv",
    $"{ColumnStart(TableIndex.TypeDef, typeof(Schedule.Coordinates).MetadataToken)}\t{blobWidth}\t" +
    $"{FieldSignature(typeof(Schedule.Coordinates), nameof(Schedule.Coordinates.X))}\t" +
    $"{FieldSignature(typeof(Schedule.Packed), nameof(Schedule.Packed.A))}\t" +
    $"{FieldSignature(typeof(Guard), nameof(Guard.Item))}\n");
using var comparisonMethods = new StreamWriter("comparison.tsv");
foreach (var type in new[] { typeof(ValueType), typeof(Type), typeof(RuntimeTypeHandle), typeof(object),
                             typeof(System.Runtime.CompilerServices.RuntimeHelpers), typeof(GC),
                             assembly.GetType("System.Runtime.CompilerServices.MethodTable"),
                             assembly.GetType("System.Runtime.CompilerServices.MethodTableAuxiliaryData"),
                             assembly.GetType("System.SpanHelpers") })
    foreach (var method in type.GetMethods(flags))
        if (method.Name is "Equals" or "GetType" or "GetRuntimeType" or "GetMethodTable" or "KeepAlive" or
            "GetRawData" or "GetNumInstanceFieldBytes" or "op_Equality" or "op_Inequality" ||
            method.Name.Contains("CanCompareBits") || method.Name == "SequenceEqual" && !method.IsGenericMethod)
        {
            var bytes = method.GetMethodBody()?.GetILAsByteArray() ?? Array.Empty<byte>();
            comparisonMethods.WriteLine($"{method.MetadataToken:X8}\t{type.FullName}::{method.Name}\t" +
                                        $"{method.GetParameters().Length}\t{Convert.ToHexString(bytes)}");
        }
using var hashMethods = new StreamWriter("hash.tsv");
foreach (var type in new[] { typeof(ValueType), typeof(HashCode), typeof(IntPtr), typeof(long),
                             typeof(System.Numerics.BitOperations), typeof(ReadOnlySpan<>),
                             typeof(System.Runtime.InteropServices.MemoryMarshal),
                             typeof(System.Runtime.CompilerServices.Unsafe),
                             assembly.GetType("Interop"), assembly.GetType("Interop+BCrypt") })
    foreach (var method in type.GetMembers(flags).OfType<MethodBase>())
        if (method.Name is "GetHashCode" or "Add" or "AddBytes" or "ToHashCode" or "Initialize" or
            "Round" or "QueueRound" or "MixState" or "MixEmptyState" or "MixFinal" or "RotateLeft" or
            ".cctor" or "GenerateGlobalSeed" or "GetRandomBytes" or "BCryptGenRandom" or "AsRef" or
            "As" or "get_Length" or ".ctor" or "ReadUnaligned" or "ByteOffset" or "IsAddressLessThan" or
            "Subtract" or "GetReference" or "CreateReadOnlySpan")
        {
            var bytes = method.GetMethodBody()?.GetILAsByteArray() ?? Array.Empty<byte>();
            hashMethods.WriteLine($"{method.MetadataToken:X8}\t{type.FullName}::{method.Name}\t" +
                                  $"{method.GetParameters().Length}\t{Convert.ToHexString(bytes)}");
        }
File.WriteAllText("seed.tsv", $"{typeof(HashCode).GetField("s_seed", flags).MetadataToken:X8}\n");
var cellHash = typeof(Cell).GetMethod(nameof(Cell.GetHashCode), flags, Type.EmptyTypes);
var alternate = typeof(NullableObject).GetMethod(nameof(NullableObject.HashEmpty), flags);
int nameWidth = metadata.GetHeapSize(HeapIndex.String) > ushort.MaxValue ? 4 : 2;
File.WriteAllText("hash-row.tsv",
    $"{ColumnStart(TableIndex.MethodDef, cellHash.MetadataToken) + 6}\t{nameWidth}\t" +
    $"{ColumnStart(TableIndex.MethodDef, alternate.MetadataToken) + 8}\n");
var parameter = typeof(Stamp<>).GetGenericArguments().Single();
File.WriteAllText("closed-rows.tsv",
    $"{ColumnStart(TableIndex.Field, cellField.MetadataToken)}\t" +
    $"{ColumnStart(TableIndex.GenericParam, parameter.MetadataToken) + sizeof(ushort)}\n");

using var references = new StreamWriter("references.tsv");
foreach (var handle in metadata.MemberReferences)
{
    var member = metadata.GetMemberReference(handle);
    if (member.GetKind() != MemberReferenceKind.Method) continue;
    if (member.Parent.Kind != HandleKind.TypeSpecification && member.Parent.Kind != HandleKind.TypeReference)
        continue;
    int token = MetadataTokens.GetToken(handle);
    MethodBase call = module.ResolveMethod(token, null, new[] { typeof(Cell) });
    Type owner = call.DeclaringType;
    if (owner != typeof(object) && owner != typeof(GC) && (!owner.IsGenericType || owner.GetGenericTypeDefinition() != typeof(Nullable<>)))
        continue;
    references.WriteLine($"{token:X8}\t{call.MetadataToken:X8}\t{call.Name}\t{call.GetParameters().Length}");
}
