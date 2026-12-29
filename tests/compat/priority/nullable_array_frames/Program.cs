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
foreach (var method in typeof(NullableArrayFrames).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"NullableArrayFrames\t{method.Name}\t" + string.Join("\t", values.Select(call)));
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
foreach (var m in typeof(NullableArrayFrames).GetMethods(flags)) Dump(m);
foreach (var m in typeof(OptionalWorker).GetMembers(flags).OfType<MethodBase>()) Dump(m);
foreach (var m in typeof(Nullable<>).GetMembers(flags).OfType<MethodBase>())
    if (m.Name is ".ctor" or "get_HasValue" or "get_Value" or "GetValueOrDefault") Dump(m);
var assembly = typeof(int).Assembly;
Dump(assembly.GetType("System.ThrowHelper").GetMethod(
     "ThrowInvalidOperationException_InvalidOperation_NoValue", flags));
Dump(assembly.GetType("System.SR").GetMethod("get_InvalidOperation_NoValue", flags));

var module = typeof(NullableArrayFrames).Module;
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
    if (!owner.IsGenericType || owner.GetGenericTypeDefinition() != typeof(Nullable<>))
        continue;
    references.WriteLine($"{token:X8}\t{call.MetadataToken:X8}\t{owner.GetGenericArguments()[0].Name}");
}
