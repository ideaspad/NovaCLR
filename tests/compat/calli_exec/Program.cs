using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10)
    throw new InvalidOperationException("Expected .NET 10");

var sites = new List<(string Entry, int Offset, int Target, int Signature)>();
var image = Emit(false);
File.WriteAllBytes("Indirect.dll", image);
var cases = Assembly.Load(image).GetType("IndirectCases", true)!;
foreach (var site in sites)
{
    var bytes = cases.GetMethod(site.Entry)!.GetMethodBody()!.GetILAsByteArray()!;
    var il = bytes.AsSpan(site.Offset);
    if (il.Length < 11 || il[0] != 0xfe || il[1] != 6 ||
        BinaryPrimitives.ReadInt32LittleEndian(il[2..]) != site.Target ||
        il[6] != 0x29 || BinaryPrimitives.ReadInt32LittleEndian(il[7..]) != site.Signature)
        throw new InvalidDataException($"Invalid ldftn/calli in {site.Entry} at {site.Offset:X4}");
}
if (sites.Count != 10)
    throw new InvalidDataException($"Unexpected call-site count {sites.Count}");

using var writer = new StreamWriter("rows.txt");
int returned = 0, exceptions = 0;
foreach (string entry in sites.Select(s => s.Entry).Distinct())
{
    var invoke = cases.GetMethod(entry)!.CreateDelegate<Func<int, int>>();
    foreach (int input in new[] { int.MinValue, -37, -1, 0, 1, 5, int.MaxValue })
    {
        try
        {
            int result = invoke(input);
            writer.WriteLine($"{entry} {input} {result} ok");
            ++returned;
        }
        catch (DivideByZeroException ex) when (input == 0 &&
            ((entry == "Divide" && ex.TargetSite?.Name == "Quotient") ||
             (entry == "Guarded" && ex.TargetSite?.Name == "Guard")))
        {
            writer.WriteLine($"{entry} {input} 0 {ex.TargetSite!.Name}");
            ++exceptions;
        }
    }
}
if (returned != 54 || exceptions != 2)
    throw new InvalidOperationException($"Unexpected coverage {returned} {exceptions}");
// The negative image is data for the NovaCLR verifier only. No native
// addresses, unmanaged target methods or native libraries are referenced.
File.WriteAllBytes("Rejected.dll", Emit(true));
Console.WriteLine(Environment.Version);
Console.WriteLine($"returns={returned} exceptions={exceptions}");

byte[] Emit(bool invalid)
{
    var md = new MetadataBuilder();
    var stream = new BlobBuilder();
    var encoder = new MethodBodyStreamEncoder(stream);
    var id = new Guid(invalid ? "8fe66a2d-1487-4159-b533-84e0528ce2bf" : "1c351b9f-915f-45c6-8ede-97b53586ef2c");
    var name = invalid ? "Rejected" : "Indirect";
    StringHandle Name(string text) => md.GetOrAddString(text);
    md.AddModule(0, Name(name + ".dll"), md.GetOrAddGuid(id), default, default);
    md.AddAssembly(Name(name), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
    var runtime = Assembly.GetExecutingAssembly().GetReferencedAssemblies().Single(a => a.Name == "System.Runtime");
    var reference = md.AddAssemblyReference(Name(runtime.Name!), runtime.Version!, default,
        md.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
    var obj = md.AddTypeReference(reference, Name("System"), Name("Object"));
    var divide = md.AddTypeReference(reference, Name("System"), Name("DivideByZeroException"));
    var firstField = MetadataTokens.FieldDefinitionHandle(1);
    var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
    md.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
    md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed | TypeAttributes.Abstract,
        default, Name("IndirectCases"), obj, firstField, firstMethod);

    // Default managed calling convention, parameter count, result and arguments.
    BlobHandle Blob(params byte[] bytes) => md.GetOrAddBlob(bytes);
    var unary = Blob(0, 1, 8, 8);
    var binary = Blob(0, 2, 8, 8, 8);
    var action = Blob(0, 1, 1, 8);
    var get = Blob(0, 0, 8);
    var empty = Blob(0, 0, 1);
    var oneArg = md.AddStandaloneSignature(unary);
    var twoArgs = md.AddStandaloneSignature(binary);
    var voidArg = md.AddStandaloneSignature(action);
    var noArgs = md.AddStandaloneSignature(get);
    var noResult = md.AddStandaloneSignature(empty);
    MethodDefinitionHandle Method(string method, BlobHandle signature, Action<InstructionEncoder> emit,
                                  StandaloneSignatureHandle locals = default)
    {
        var il = new InstructionEncoder(new BlobBuilder(), new ControlFlowBuilder());
        emit(il);
        il.OpCode(ILOpCode.Ret);
        return md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
            MethodImplAttributes.IL | MethodImplAttributes.NoInlining, Name(method), signature,
            encoder.AddMethodBody(il, 4, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
    }

    void Indirect(string method, InstructionEncoder il, MethodDefinitionHandle target,
                  StandaloneSignatureHandle signature)
    {
        if (!invalid)
            sites.Add((method, il.Offset, MetadataTokens.GetToken(target), MetadataTokens.GetToken(signature)));
        il.OpCode(ILOpCode.Ldftn);
        il.Token(target);
        il.OpCode(ILOpCode.Calli);
        il.Token(signature);
    }

    var left = Method("Left", binary, il =>
    {
        il.LoadArgument(0);
        il.LoadConstantI4(31);
        il.OpCode(ILOpCode.Mul);
        il.LoadArgument(1);
        il.OpCode(ILOpCode.Sub);
    });
    var right = Method("Right", binary, il =>
    {
        il.LoadArgument(1);
        il.LoadConstantI4(19);
        il.OpCode(ILOpCode.Mul);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Add);
    });
    var quotient = Method("Quotient", unary, il =>
    {
        il.LoadConstantI4(120);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Div);
    });
    var guard = Method("Guard", action, il =>
    {
        il.LoadConstantI4(23);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Div);
        il.OpCode(ILOpCode.Pop);
    });
    if (invalid)
    {
        void Reject(string entry, MethodDefinitionHandle target, StandaloneSignatureHandle signature)
        {
            Method(entry, unary, il =>
            {
                // Premature execution would fault before reaching the call.
                il.LoadConstantI4(1);
                il.LoadConstantI4(0);
                il.OpCode(ILOpCode.Div);
                il.OpCode(ILOpCode.Pop);
                il.LoadArgument(0);
                Indirect(entry, il, target, signature);
            });
        }
        Reject("Cdecl", quotient, md.AddStandaloneSignature(Blob(1, 1, 8, 8)));
        Reject("WrongArity", left, oneArg);
        Reject("WrongReturn", guard, oneArg);
    }
    else
    {
        var constant = Method("Constant", get, il => il.LoadConstantI4(61));
        var noop = Method("Nop", empty, _ => { });
        var first = Method("LeftSite", unary, il =>
        {
            il.LoadArgument(0);
            il.LoadConstantI4(7);
            Indirect("LeftSite", il, left, twoArgs);
        });
        Method("RightSite", unary, il =>
        {
            il.LoadConstantI4(7);
            il.LoadArgument(0);
            Indirect("RightSite", il, right, twoArgs);
        });
        Method("Both", unary, il =>
        {
            il.LoadArgument(0);
            il.LoadConstantI4(7);
            Indirect("Both", il, left, twoArgs);
            il.LoadConstantI4(3);
            il.OpCode(ILOpCode.Mul);
            il.LoadConstantI4(11);
            il.LoadArgument(0);
            Indirect("Both", il, right, twoArgs);
            il.OpCode(ILOpCode.Add);
        });
        Method("Nested", unary, il =>
        {
            il.LoadArgument(0);
            Indirect("Nested", il, first, oneArg);
        });
        Method("Divide", unary, il =>
        {
            il.LoadArgument(0);
            Indirect("Divide", il, quotient, oneArg);
        });
        Method("Guarded", unary, il =>
        {
            il.LoadArgument(0);
            il.LoadArgument(0);
            Indirect("Guarded", il, guard, voidArg);
            il.LoadConstantI4(13);
            il.OpCode(ILOpCode.Add);
        });
        Method("NoArgs", unary, il =>
        {
            il.LoadArgument(0);
            Indirect("NoArgs", il, noop, noResult);
            Indirect("NoArgs", il, constant, noArgs);
            il.OpCode(ILOpCode.Sub);
        });
        Method("Catch", unary, il =>
        {
            var start = il.DefineLabel();
            var handler = il.DefineLabel();
            var end = il.DefineLabel();
            il.MarkLabel(start);
            il.LoadArgument(0);
            Indirect("Catch", il, quotient, oneArg);
            il.StoreLocal(0);
            il.Branch(ILOpCode.Leave_s, end);
            il.MarkLabel(handler);
            il.OpCode(ILOpCode.Pop);
            il.LoadConstantI4(-937);
            il.StoreLocal(0);
            il.Branch(ILOpCode.Leave_s, end);
            il.MarkLabel(end);
            il.LoadLocal(0);
            il.ControlFlowBuilder!.AddCatchRegion(start, handler, handler, end, divide);
        }, md.AddStandaloneSignature(Blob(7, 1, 8)));
    }

    var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
        stream, deterministicIdProvider: _ => new BlobContentId(id, 0));
    var bytes = new BlobBuilder();
    pe.Serialize(bytes);
    return bytes.ToArray();
}
