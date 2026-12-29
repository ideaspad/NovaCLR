using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentUICulture = CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(OptionalEnumBoxes).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"OptionalEnumBoxes\t{method.Name}\t" + string.Join("\t", values.Select(call)));
}

// Discover active signatures, tokens, and bodies from the same images that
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
foreach (var m in typeof(OptionalEnumBoxes).GetMethods(flags)) Dump(m);
foreach (var m in typeof(Nullable<>).GetMembers(flags).OfType<MethodBase>())
    if (m.Name is ".ctor" or "get_HasValue" or "get_Value" or "GetValueOrDefault" or "Equals" or "GetHashCode")
        Dump(m);
Dump(typeof(Nullable).GetMethod("Equals", flags));
Dump(typeof(Enum).GetMethod("Equals", flags, new[] { typeof(object) }));
Dump(typeof(Enum).GetMethod("GetHashCode", flags, Type.EmptyTypes));
var assembly = typeof(int).Assembly;
Dump(assembly.GetType("System.ThrowHelper").GetMethod(
     "ThrowInvalidOperationException_InvalidOperation_NoValue", flags));
Dump(assembly.GetType("System.SR").GetMethod("get_InvalidOperation_NoValue", flags));
Dump(assembly.GetType("System.Collections.Generic.EqualityComparer`1").GetMethod("get_Default", flags));
Dump(assembly.GetType("System.Collections.Generic.EnumEqualityComparer`1").GetMethods(flags)
     .Single(m => m.Name == "Equals" && m.GetParameters().Length == 2));

var module = typeof(OptionalEnumBoxes).Module;
using var pe = new PEReader(File.OpenRead(module.FullyQualifiedName));
var metadata = pe.GetMetadataReader();
using var references = new StreamWriter("references.tsv");
foreach (var handle in metadata.MemberReferences)
{
    var member = metadata.GetMemberReference(handle);
    if (member.GetKind() != MemberReferenceKind.Method) continue;
    if (member.Parent.Kind != HandleKind.TypeSpecification && member.Parent.Kind != HandleKind.TypeReference)
        continue;
    int token = MetadataTokens.GetToken(handle);
    MethodBase call = module.ResolveMethod(token);
    Type owner = call.DeclaringType;
    if (owner == typeof(GC) && call.Name == nameof(GC.Collect) && call.GetParameters().Length == 0)
        File.WriteAllText("gc.txt", $"{token:X8}");
    if (owner == typeof(object) && (call.Name == nameof(object.Equals) || call.Name == nameof(object.GetHashCode)) &&
        !call.IsStatic)
        references.WriteLine($"{token:X8}\t{call.MetadataToken:X8}\tObject.{call.Name}");
    if (!owner.IsGenericType || owner.GetGenericTypeDefinition() != typeof(Nullable<>))
        continue;
    references.WriteLine($"{token:X8}\t{call.MetadataToken:X8}\t{owner.GetGenericArguments()[0].Name}");
}
for (int row = 1; row <= metadata.GetTableRowCount(TableIndex.MethodSpec); row++)
{
    var handle = MetadataTokens.MethodSpecificationHandle(row);
    int token = MetadataTokens.GetToken(handle);
    MethodBase call = module.ResolveMethod(token);
    if (call.DeclaringType == typeof(Nullable) && call.Name == nameof(Nullable.Equals))
    {
        var arg = call.GetGenericArguments()[0].Name;
        references.WriteLine($"{token:X8}\t{call.MetadataToken:X8}\tNullable.Equals<{arg}>");
    }
}
using var specs = new StreamWriter("typespecs.tsv");
for (int row = 1; row <= metadata.GetTableRowCount(TableIndex.TypeSpec); row++)
{
    var handle = MetadataTokens.TypeSpecificationHandle(row);
    int token = MetadataTokens.GetToken(handle);
    Type resolved = module.ResolveType(token);
    if (resolved.IsGenericType && resolved.GetGenericTypeDefinition() == typeof(Nullable<>))
        specs.WriteLine($"{token:X8}\tNullable<{resolved.GetGenericArguments()[0].Name}>");
}
