using System.Buffers.Binary;
using System.Collections.ObjectModel;
using System.Dynamic;
using System.Globalization;
using System.Linq.Expressions;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "BinderRefs";
const string entry = "BindConvert";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("47e8f54d-ec02-438a-a1ba-a7eee9e37eeb");
StringHandle Name(string name) => md.GetOrAddString(name);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
AssemblyReferenceHandle Framework(string name) => md.AddAssemblyReference(Name(name),
    new Version(10, 0, 0, 0), default, md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var runtime = Framework("System.Runtime");
var expressions = Framework("System.Linq.Expressions");
var csharp = Framework("Microsoft.CSharp");
TypeReferenceHandle SystemType(string name, string ns = "System") => md.AddTypeReference(runtime, Name(ns), Name(name));
TypeReferenceHandle Expr(string name, string ns = "System.Linq.Expressions") =>
    md.AddTypeReference(expressions, Name(ns), Name(name));
TypeReferenceHandle CSharp(string name) => md.AddTypeReference(csharp, Name("Microsoft.CSharp.RuntimeBinder"), Name(name));
var obj = SystemType("Object");
var i32 = SystemType("Int32");
var type = SystemType("Type");
var handle = SystemType("RuntimeTypeHandle");
var list = SystemType("IList`1", "System.Collections.Generic");
var collection = SystemType("ReadOnlyCollection`1", "System.Collections.ObjectModel");
var expression = Expr("Expression");
var parameter = Expr("ParameterExpression");
var label = Expr("LabelTarget");
var branch = Expr("ConditionalExpression");
var jump = Expr("GotoExpression");
var nodeType = Expr("ExpressionType");
var site = Expr("CallSiteBinder", "System.Runtime.CompilerServices");
var binder = Expr("DynamicMetaObjectBinder", "System.Dynamic");
var factory = CSharp("Binder");
var flags = CSharp("CSharpBinderFlags");
var firstField = MetadataTokens.FieldDefinitionHandle(1);
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
var context = md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), obj, firstField, firstMethod);

byte Enc(TypeReferenceHandle t)
{
    int value = CodedIndex.TypeDefOrRef(t);
    return value < 128 ? (byte)value : throw new InvalidDataException("TypeRef compression");
}
MemberReferenceHandle Ref(EntityHandle parent, string name, params byte[] sig) =>
    md.AddMemberReference(parent, Name(name), md.GetOrAddBlob(sig));
byte[] view = [0x15, 0x12, Enc(collection), 1, 0x12, Enc(parameter)];
var closed = md.AddTypeSpecification(md.GetOrAddBlob(view));
// Name the framework override itself. Ordinary C# calls typically name
// the virtual slot on CallSiteBinder even with a strongly typed receiver.
var target = Ref(binder, "Bind", [0x20, 3, 0x12, Enc(expression), 0x1d, 0x1c, .. view, 0x12, Enc(label)]);
var getType = Ref(type, "GetTypeFromHandle", 0, 1, 0x12, Enc(type), 0x11, Enc(handle));
var convert = Ref(factory, "Convert", 0, 3, 0x12, Enc(site), 0x11, Enc(flags), 0x12, Enc(type), 0x12, Enc(type));
var makeParameter = Ref(expression, "Parameter", 0, 1, 0x12, Enc(parameter), 0x12, Enc(type));
var makeLabel = Ref(expression, "Label", 0, 1, 0x12, Enc(label), 0x12, Enc(type));
var makeView = Ref(closed, ".ctor", 0x20, 1, 1, 0x15, 0x12, Enc(list), 1, 0x13, 0);
var readTest = Ref(branch, "get_Test", 0x20, 0, 0x12, Enc(expression));
var readTrue = Ref(branch, "get_IfTrue", 0x20, 0, 0x12, Enc(expression));
var readKind = Ref(expression, "get_NodeType", 0x20, 0, 0x11, Enc(nodeType));
var readValue = Ref(jump, "get_Value", 0x20, 0, 0x12, Enc(expression));
var readLabel = Ref(jump, "get_Target", 0x20, 0, 0x12, Enc(label));
var locals = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] {
    7, 4, 0x12, Enc(parameter), 0x12, Enc(label), 0x12, Enc(branch), 0x12, Enc(jump)
}));
var il = new InstructionEncoder(new BlobBuilder());
void Emit(ILOpCode opcode, EntityHandle token) { il.OpCode(opcode); il.Token(token); }
void LoadType(EntityHandle t) { Emit(ILOpCode.Ldtoken, t); il.Call(getType); }
LoadType(i32);
il.Call(makeParameter);
il.StoreLocal(0);
LoadType(i32);
il.Call(makeLabel);
il.StoreLocal(1);
il.LoadConstantI4(0);
LoadType(i32);
LoadType(context);
il.Call(convert);
Emit(ILOpCode.Castclass, binder);
il.LoadConstantI4(1);
Emit(ILOpCode.Newarr, obj);
il.OpCode(ILOpCode.Dup);
il.LoadConstantI4(0);
il.LoadArgument(0);
Emit(ILOpCode.Box, i32);
il.OpCode(ILOpCode.Stelem_ref);
il.LoadConstantI4(1);
Emit(ILOpCode.Newarr, parameter);
il.OpCode(ILOpCode.Dup);
il.LoadConstantI4(0);
il.LoadLocal(0);
il.OpCode(ILOpCode.Stelem_ref);
Emit(ILOpCode.Newobj, makeView);
il.LoadLocal(1);
int offset = il.Offset;
il.Call(target);
Emit(ILOpCode.Castclass, branch);
il.StoreLocal(2);
il.LoadLocal(2);
il.Call(readTrue);
Emit(ILOpCode.Castclass, jump);
il.StoreLocal(3);
// Include the actual rule test and both return identities in the result.
il.LoadArgument(0);
il.LoadLocal(2);
il.Call(readTest);
Emit(ILOpCode.Callvirt, readKind);
il.OpCode(ILOpCode.Add);
il.LoadLocal(3);
il.Call(readValue);
il.LoadLocal(0);
il.OpCode(ILOpCode.Ceq);
il.LoadConstantI4(100);
il.OpCode(ILOpCode.Mul);
il.OpCode(ILOpCode.Add);
il.LoadLocal(3);
il.Call(readLabel);
il.LoadLocal(1);
il.OpCode(ILOpCode.Ceq);
il.LoadConstantI4(1000);
il.OpCode(ILOpCode.Mul);
il.OpCode(ILOpCode.Add);
il.OpCode(ILOpCode.Ret);
md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
    Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
    bodies.AddMethodBody(il, 6, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
var method = Assembly.Load(image).GetType(owner, true)!.GetMethod(entry)!;
var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
int token = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(offset + 1));
var actual = (MethodInfo)method.Module.ResolveMethod(token)!;
Type[] parameters = [typeof(object[]), typeof(ReadOnlyCollection<ParameterExpression>), typeof(LabelTarget)];
if (bytes[offset] != 0x28 || token != MetadataTokens.GetToken(target) || token != 0x0A000001 ||
    actual.DeclaringType != typeof(DynamicMetaObjectBinder) || actual.Name != "Bind" ||
    !actual.IsPublic || actual.IsStatic || actual.ReturnType != typeof(Expression) ||
    !actual.GetParameters().Select(p => p.ParameterType).SequenceEqual(parameters))
    throw new InvalidDataException("Wrong DynamicMetaObjectBinder.Bind declaration");
var call = method.CreateDelegate<Func<int, int>>();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
File.WriteAllText("cases.tsv", $"{owner}\t{entry}\t{string.Join("\t", values)}\n");
File.WriteAllText("sites.tsv", $"{owner}::{entry}\tIL_{offset:X4}\t28\t{token:X8}\t" +
    $"{owner}::{entry}\t{method.MetadataToken:X8}\n");
Console.WriteLine($"{Environment.Version} 1");
