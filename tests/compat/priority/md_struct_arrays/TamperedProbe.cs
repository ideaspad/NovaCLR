using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

public static class TamperedProbe
{
    private static readonly byte[] RuntimeKeyToken = { 0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a };

    private static void EmitTamperedMatrix(string path)
    {
        var mb = new MetadataBuilder();
        var ilBlob = new BlobBuilder();
        var ilStream = new MethodBodyStreamEncoder(ilBlob);

        mb.AddModule(0, mb.GetOrAddString("TamperedMatrix.dll"),
            mb.GetOrAddGuid(new Guid("33333333-4444-5555-6666-777777777701")), default, default);
        mb.AddAssembly(mb.GetOrAddString("TamperedMatrix"), new Version(1, 0, 0, 0),
            default, default, 0, AssemblyHashAlgorithm.Sha1);
        var sysRuntime = mb.AddAssemblyReference(
            mb.GetOrAddString("System.Runtime"), new Version(10, 0, 0, 0), default,
            mb.GetOrAddBlob(RuntimeKeyToken), default, default);
        var sysObject = mb.AddTypeReference(sysRuntime, mb.GetOrAddString("System"), mb.GetOrAddString("Object"));
        var sysValueType = mb.AddTypeReference(sysRuntime, mb.GetOrAddString("System"), mb.GetOrAddString("ValueType"));

        // TypeDef 1: <Module>
        mb.AddTypeDefinition(TypeAttributes.NotPublic, default, mb.GetOrAddString("<Module>"), default,
            MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));

        int nextField = 1;
        int nextMethod = 1;
        const TypeAttributes seqStruct =
            TypeAttributes.Public | TypeAttributes.SequentialLayout | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit;

        // TypeDef 2: Pt { public int X; }
        int ptField = nextField;
        {
            var fb = new BlobBuilder();
            new BlobEncoder(fb).FieldSignature().Int32();
            mb.AddFieldDefinition(FieldAttributes.Public, mb.GetOrAddString("X"), mb.GetOrAddBlob(fb));
            nextField++;
        }
        var tdPt = mb.AddTypeDefinition(seqStruct, default, mb.GetOrAddString("Pt"), sysValueType,
            MetadataTokens.FieldDefinitionHandle(ptField), MetadataTokens.MethodDefinitionHandle(nextMethod));

        // TypeDef 3: OtherPt { public int X; }
        int optField = nextField;
        {
            var fb = new BlobBuilder();
            new BlobEncoder(fb).FieldSignature().Int32();
            mb.AddFieldDefinition(FieldAttributes.Public, mb.GetOrAddString("X"), mb.GetOrAddBlob(fb));
            nextField++;
        }
        var tdOtherPt = mb.AddTypeDefinition(seqStruct, default, mb.GetOrAddString("OtherPt"), sysValueType,
            MetadataTokens.FieldDefinitionHandle(optField), MetadataTokens.MethodDefinitionHandle(nextMethod));

        // TypeDef 4: Pair`2 { public T1 A; public T2 B; }
        int pairField = nextField;
        {
            var fb0 = new BlobBuilder();
            new BlobEncoder(fb0).FieldSignature().GenericTypeParameter(0);
            mb.AddFieldDefinition(FieldAttributes.Public, mb.GetOrAddString("A"), mb.GetOrAddBlob(fb0));
            nextField++;
            var fb1 = new BlobBuilder();
            new BlobEncoder(fb1).FieldSignature().GenericTypeParameter(1);
            mb.AddFieldDefinition(FieldAttributes.Public, mb.GetOrAddString("B"), mb.GetOrAddBlob(fb1));
            nextField++;
        }
        var tdPair = mb.AddTypeDefinition(seqStruct, default, mb.GetOrAddString("Pair`2"), sysValueType,
            MetadataTokens.FieldDefinitionHandle(pairField), MetadataTokens.MethodDefinitionHandle(nextMethod));
        mb.AddGenericParameter(tdPair, GenericParameterAttributes.None, mb.GetOrAddString("T1"), 0);
        mb.AddGenericParameter(tdPair, GenericParameterAttributes.None, mb.GetOrAddString("T2"), 1);

        // Helper TypeSpecs
        // 1. Pt[,]
        var tsPt2Blob = new BlobBuilder();
        {
            new BlobEncoder(tsPt2Blob).TypeSpecificationSignature().Array(
                e => e.Type(tdPt, isValueType: true),
                s => s.Shape(rank: 2, sizes: System.Collections.Immutable.ImmutableArray<int>.Empty,
                    lowerBounds: System.Collections.Immutable.ImmutableArray.Create(0, 0)));
        }
        var tsPt2 = mb.AddTypeSpecification(mb.GetOrAddBlob(tsPt2Blob));

        // 2. Pair<int, string>[,]
        var tsPair2Blob = new BlobBuilder();
        {
            new BlobEncoder(tsPair2Blob).TypeSpecificationSignature().Array(
                e =>
                {
                    var inst = e.GenericInstantiation(tdPair, 2, isValueType: true);
                    inst.AddArgument().Int32();
                    inst.AddArgument().String();
                },
                s => s.Shape(rank: 2, sizes: System.Collections.Immutable.ImmutableArray<int>.Empty,
                    lowerBounds: System.Collections.Immutable.ImmutableArray.Create(0, 0)));
        }
        var tsPair2 = mb.AddTypeSpecification(mb.GetOrAddBlob(tsPair2Blob));

        // 3. Non-zero lower bound TypeSpec: Pt[1.., 0..]
        var tsNonZeroBlob = new BlobBuilder();
        {
            new BlobEncoder(tsNonZeroBlob).TypeSpecificationSignature().Array(
                e => e.Type(tdPt, isValueType: true),
                s => s.Shape(rank: 2, sizes: System.Collections.Immutable.ImmutableArray<int>.Empty,
                    lowerBounds: System.Collections.Immutable.ImmutableArray.Create(1, 0)));
        }
        var tsNonZero = mb.AddTypeSpecification(mb.GetOrAddBlob(tsNonZeroBlob));

        // 4. Rank 33 TypeSpec: Pt[,,,...33]
        var tsRank33Blob = new BlobBuilder();
        {
            var zeros = System.Collections.Immutable.ImmutableArray.CreateBuilder<int>(33);
            for (int i = 0; i < 33; i++) zeros.Add(0);
            new BlobEncoder(tsRank33Blob).TypeSpecificationSignature().Array(
                e => e.Type(tdPt, isValueType: true),
                s => s.Shape(rank: 33, sizes: System.Collections.Immutable.ImmutableArray<int>.Empty, lowerBounds: zeros.MoveToImmutable()));
        }
        var tsRank33 = mb.AddTypeSpecification(mb.GetOrAddBlob(tsRank33Blob));

        // Valid Pt[,]::.ctor(int, int)
        var ctorPt2Sig = new BlobBuilder();
        new BlobEncoder(ctorPt2Sig).MethodSignature(isInstanceMethod: true).Parameters(2,
            r => r.Void(),
            p => { p.AddParameter().Type().Int32(); p.AddParameter().Type().Int32(); });
        var mrPt2Ctor = mb.AddMemberReference(tsPt2, mb.GetOrAddString(".ctor"), mb.GetOrAddBlob(ctorPt2Sig));

        // Tampered #1: Pt[,]::Get(int, int, int) (3 indices on rank-2 array!)
        var badRankGetSig = new BlobBuilder();
        new BlobEncoder(badRankGetSig).MethodSignature(isInstanceMethod: true).Parameters(3,
            r => r.Type().Type(tdPt, isValueType: true),
            p => { p.AddParameter().Type().Int32(); p.AddParameter().Type().Int32(); p.AddParameter().Type().Int32(); });
        var mrBadRankGet = mb.AddMemberReference(tsPt2, mb.GetOrAddString("Get"), mb.GetOrAddBlob(badRankGetSig));

        // Tampered #2: Pt[,]::Set(int, int, OtherPt) (wrong element type!)
        var badElemSetSig = new BlobBuilder();
        new BlobEncoder(badElemSetSig).MethodSignature(isInstanceMethod: true).Parameters(3,
            r => r.Void(),
            p =>
            {
                p.AddParameter().Type().Int32();
                p.AddParameter().Type().Int32();
                p.AddParameter().Type().Type(tdOtherPt, isValueType: true);
            });
        var mrBadElemSet = mb.AddMemberReference(tsPt2, mb.GetOrAddString("Set"), mb.GetOrAddBlob(badElemSetSig));

        // Valid Pair<int, string>[,]::.ctor(int, int)
        var mrPair2Ctor = mb.AddMemberReference(tsPair2, mb.GetOrAddString(".ctor"), mb.GetOrAddBlob(ctorPt2Sig));

        // Tampered #3: Pair<int, string>[,]::Get(int, int) returning Pair<string, int> (swapped generic args!)
        var badGenGetSig = new BlobBuilder();
        new BlobEncoder(badGenGetSig).MethodSignature(isInstanceMethod: true).Parameters(2,
            r =>
            {
                var inst = r.Type().GenericInstantiation(tdPair, 2, isValueType: true);
                inst.AddArgument().String();
                inst.AddArgument().Int32();
            },
            p => { p.AddParameter().Type().Int32(); p.AddParameter().Type().Int32(); });
        var mrBadGenGet = mb.AddMemberReference(tsPair2, mb.GetOrAddString("Get"), mb.GetOrAddBlob(badGenGetSig));

        // Tampered #4: Non-canonical local variable signature: Pt[1.., 0..]
        // Tampered #5: Wrong constructor arity: Pt[,]::.ctor(int, int, int) (3 args on rank 2!)
        var badCtorSig = new BlobBuilder();
        new BlobEncoder(badCtorSig).MethodSignature(isInstanceMethod: true).Parameters(3,
            r => r.Void(),
            p => { p.AddParameter().Type().Int32(); p.AddParameter().Type().Int32(); p.AddParameter().Type().Int32(); });
        var mrBadCtorArity = mb.AddMemberReference(tsPt2, mb.GetOrAddString(".ctor"), mb.GetOrAddBlob(badCtorSig));

        // Tampered #6: Rank-33 .ctor (33 ints)
        var rank33CtorSig = new BlobBuilder();
        new BlobEncoder(rank33CtorSig).MethodSignature(isInstanceMethod: true).Parameters(33,
            r => r.Void(),
            p => { for (int i = 0; i < 33; i++) p.AddParameter().Type().Int32(); });
        var mrRank33Ctor = mb.AddMemberReference(tsRank33, mb.GetOrAddString(".ctor"), mb.GetOrAddBlob(rank33CtorSig));

        int casesFirstMethod = nextMethod;
        void AddIntMethod(string name, int bodyOffset)
        {
            var sig = new BlobBuilder();
            new BlobEncoder(sig).MethodSignature().Parameters(1, r => r.Type().Int32(), p => p.AddParameter().Type().Int32());
            mb.AddMethodDefinition(
                MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig,
                MethodImplAttributes.IL, mb.GetOrAddString(name), mb.GetOrAddBlob(sig), bodyOffset,
                MetadataTokens.ParameterHandle(1));
            nextMethod++;
        }

        // Control(int x) => x ^ 0x3333
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadArgument(0);
            il.LoadConstantI4(0x3333);
            il.OpCode(ILOpCode.Xor);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("Control", ilStream.AddMethodBody(il, maxStack: 4));
        }

        // RefuseWrongRankGet(int x)
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadConstantI4(2); il.LoadConstantI4(2);
            il.OpCode(ILOpCode.Newobj); il.Token(mrPt2Ctor);
            il.LoadConstantI4(0); il.LoadConstantI4(0); il.LoadConstantI4(0);
            il.OpCode(ILOpCode.Call); il.Token(mrBadRankGet);
            il.OpCode(ILOpCode.Pop);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("RefuseWrongRankGet", ilStream.AddMethodBody(il, maxStack: 8));
        }

        // RefuseWrongElementSet(int x)
        {
            var locBlob = new BlobBuilder();
            new BlobEncoder(locBlob).LocalVariableSignature(1).AddVariable().Type().Type(tdOtherPt, isValueType: true);
            var locSig = mb.AddStandaloneSignature(mb.GetOrAddBlob(locBlob));
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadConstantI4(2); il.LoadConstantI4(2);
            il.OpCode(ILOpCode.Newobj); il.Token(mrPt2Ctor);
            il.LoadConstantI4(0); il.LoadConstantI4(0); il.LoadLocal(0);
            il.OpCode(ILOpCode.Call); il.Token(mrBadElemSet);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("RefuseWrongElementSet", ilStream.AddMethodBody(il, maxStack: 8, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        // RefuseWrongGenericArg(int x)
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadConstantI4(2); il.LoadConstantI4(2);
            il.OpCode(ILOpCode.Newobj); il.Token(mrPair2Ctor);
            il.LoadConstantI4(0); il.LoadConstantI4(0);
            il.OpCode(ILOpCode.Call); il.Token(mrBadGenGet);
            il.OpCode(ILOpCode.Pop);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("RefuseWrongGenericArg", ilStream.AddMethodBody(il, maxStack: 8));
        }

        // RefuseNonCanonicalLocal(int x): local variable has non-zero lower bound Pt[1.., 0..]
        {
            var locBlob = new BlobBuilder();
            new BlobEncoder(locBlob).LocalVariableSignature(1).AddVariable().Type().Array(
                e => e.Type(tdPt, isValueType: true),
                s => s.Shape(rank: 2, sizes: System.Collections.Immutable.ImmutableArray<int>.Empty,
                    lowerBounds: System.Collections.Immutable.ImmutableArray.Create(1, 0)));
            var locSig = mb.AddStandaloneSignature(mb.GetOrAddBlob(locBlob));
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("RefuseNonCanonicalLocal", ilStream.AddMethodBody(il, maxStack: 4, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        // RefuseWrongCtorArity(int x): Pt[,]::.ctor(int, int, int)
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadConstantI4(2); il.LoadConstantI4(2); il.LoadConstantI4(2);
            il.OpCode(ILOpCode.Newobj); il.Token(mrBadCtorArity);
            il.OpCode(ILOpCode.Pop);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("RefuseWrongCtorArity", ilStream.AddMethodBody(il, maxStack: 6));
        }

        // RefuseRank33(int x)
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            for (int i = 0; i < 33; i++) il.LoadConstantI4(1);
            il.OpCode(ILOpCode.Newobj); il.Token(mrRank33Ctor);
            il.OpCode(ILOpCode.Pop);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            AddIntMethod("RefuseRank33", ilStream.AddMethodBody(il, maxStack: 40));
        }

        mb.AddTypeDefinition(
            TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit,
            default, mb.GetOrAddString("TamperedMatrixCases"), sysObject,
            MetadataTokens.FieldDefinitionHandle(nextField),
            MetadataTokens.MethodDefinitionHandle(casesFirstMethod));

        var peBuilder = new ManagedPEBuilder(
            PEHeaderBuilder.CreateLibraryHeader(),
            new MetadataRootBuilder(mb),
            ilBlob,
            flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(new Guid("33333333-4444-5555-6666-777777777702"), 0x05040302u));
        var peBlob = new BlobBuilder();
        peBuilder.Serialize(peBlob);
        File.WriteAllBytes(path, peBlob.ToArray());
    }

    public static void Main(string[] args)
    {
        string outDir = args.Length > 0 ? args[0] : ".";
        string dllPath = Path.GetFullPath(Path.Combine(outDir, "TamperedMatrix.dll"));
        EmitTamperedMatrix(dllPath);

        var alc = new AssemblyLoadContext("tampered-md", isCollectible: true);
        try
        {
            var asm = alc.LoadFromAssemblyPath(dllPath);
            var type = asm.GetType("TamperedMatrixCases", throwOnError: true)!;
            var ctrl = type.GetMethod("Control", BindingFlags.Public | BindingFlags.Static)!;
            if ((int)ctrl.Invoke(null, new object[] { 42 })! != (42 ^ 0x3333))
                throw new Exception("TamperedMatrix Control mismatch");

            foreach (var name in new[] {
                "RefuseWrongRankGet", "RefuseWrongElementSet", "RefuseWrongGenericArg", "RefuseWrongCtorArity", "RefuseRank33"
            })
            {
                var mi = type.GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
                bool faulted = false;
                string kind = "";
                try
                {
                    mi.Invoke(null, new object[] { 0 });
                }
                catch (TargetInvocationException tie) when (tie.InnerException != null)
                {
                    faulted = true;
                    kind = tie.InnerException.GetType().Name;
                }
                catch (Exception ex)
                {
                    faulted = true;
                    kind = ex.GetType().Name;
                }
                if (!faulted)
                    throw new Exception($"Expected .NET 10.0.14 to fault on {name}");
                Console.WriteLine($"ORACLE_REJECT\t{name}\t{kind}");
            }
        }
        finally
        {
            alc.Unload();
        }
    }
}
