using System;
using System.Collections.Immutable;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

public static class RawIlProbe
{
    private static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
    private static readonly byte[] RuntimeKeyToken = { 0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a };

    private sealed class BuilderCtx
    {
        public readonly MetadataBuilder Mb = new MetadataBuilder();
        public readonly BlobBuilder IlBlob = new BlobBuilder();
        public readonly MethodBodyStreamEncoder Il;
        public readonly TypeReferenceHandle SysObject;
        public readonly TypeReferenceHandle SysValueType;
        public readonly TypeReferenceHandle SysString;
        public readonly TypeReferenceHandle SysNre;
        public readonly TypeReferenceHandle SysIce;
        public readonly MemberReferenceHandle StrGetLength;
        public int NextFieldRid = 1;
        public int NextMethodRid = 1;

        public BuilderCtx(string assemblyName, Guid mvid)
        {
            Il = new MethodBodyStreamEncoder(IlBlob);
            Mb.AddModule(0, Mb.GetOrAddString(assemblyName + ".dll"), Mb.GetOrAddGuid(mvid), default, default);
            Mb.AddAssembly(Mb.GetOrAddString(assemblyName), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha1);
            var sysRuntime = Mb.AddAssemblyReference(
                Mb.GetOrAddString("System.Runtime"), new Version(10, 0, 0, 0), default,
                Mb.GetOrAddBlob(RuntimeKeyToken), default, default);
            SysObject = Mb.AddTypeReference(sysRuntime, Mb.GetOrAddString("System"), Mb.GetOrAddString("Object"));
            SysValueType = Mb.AddTypeReference(sysRuntime, Mb.GetOrAddString("System"), Mb.GetOrAddString("ValueType"));
            SysString = Mb.AddTypeReference(sysRuntime, Mb.GetOrAddString("System"), Mb.GetOrAddString("String"));
            SysNre = Mb.AddTypeReference(sysRuntime, Mb.GetOrAddString("System"), Mb.GetOrAddString("NullReferenceException"));
            SysIce = Mb.AddTypeReference(sysRuntime, Mb.GetOrAddString("System"), Mb.GetOrAddString("InvalidCastException"));

            var lenSig = new BlobBuilder();
            new BlobEncoder(lenSig).MethodSignature(isInstanceMethod: true).Parameters(0, r => r.Type().Int32(), _ => { });
            StrGetLength = Mb.AddMemberReference(SysString, Mb.GetOrAddString("get_Length"), Mb.GetOrAddBlob(lenSig));

            Mb.AddTypeDefinition(
                TypeAttributes.NotPublic, default, Mb.GetOrAddString("<Module>"), default,
                MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        }

        public FieldDefinitionHandle AddField(string name, Action<SignatureTypeEncoder> encodeType, int? offset)
        {
            var blob = new BlobBuilder();
            encodeType(new BlobEncoder(blob).FieldSignature());
            var handle = Mb.AddFieldDefinition(FieldAttributes.Public, Mb.GetOrAddString(name), Mb.GetOrAddBlob(blob));
            NextFieldRid++;
            if (offset.HasValue)
                Mb.AddFieldLayout(handle, offset.Value);
            return handle;
        }

        public MethodDefinitionHandle AddIntMethod(string name, int bodyOffset)
        {
            var sig = new BlobBuilder();
            new BlobEncoder(sig).MethodSignature().Parameters(1, r => r.Type().Int32(), p => p.AddParameter().Type().Int32());
            var handle = Mb.AddMethodDefinition(
                MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig,
                MethodImplAttributes.IL, Mb.GetOrAddString(name), Mb.GetOrAddBlob(sig), bodyOffset,
                MetadataTokens.ParameterHandle(1));
            NextMethodRid++;
            return handle;
        }

        public byte[] ToBytes(Guid contentId)
        {
            var peBuilder = new ManagedPEBuilder(
                PEHeaderBuilder.CreateLibraryHeader(),
                new MetadataRootBuilder(Mb),
                IlBlob,
                flags: CorFlags.ILOnly,
                deterministicIdProvider: _ => new BlobContentId(contentId, 0x04030201u));
            var peBlob = new BlobBuilder();
            peBuilder.Serialize(peBlob);
            return peBlob.ToArray();
        }

        public void WriteTo(string path, Guid contentId)
        {
            File.WriteAllBytes(path, ToBytes(contentId));
        }
    }

    private static void EmitRawUnbox(string path)
    {
        var ctx = new BuilderCtx("RawUnbox", new Guid("11111111-2222-3333-4444-555555555501"));
        const TypeAttributes explicitStruct =
            TypeAttributes.Public | TypeAttributes.ExplicitLayout | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit;

        // TypeDef 2: RawUnion (Pack=1, Size=12)
        int rawUnionFirstField = ctx.NextFieldRid;
        var fA = ctx.AddField("A", t => t.Int32(), 0);
        var fF = ctx.AddField("F", t => t.Single(), 0);
        var fB = ctx.AddField("B", t => t.Int32(), 4);
        var fC = ctx.AddField("C", t => t.Int32(), 8);
        var rawUnion = ctx.Mb.AddTypeDefinition(
            explicitStruct, default, ctx.Mb.GetOrAddString("RawUnion"), ctx.SysValueType,
            MetadataTokens.FieldDefinitionHandle(rawUnionFirstField),
            MetadataTokens.MethodDefinitionHandle(ctx.NextMethodRid));
        ctx.Mb.AddTypeLayout(rawUnion, packingSize: 1, size: 12);

        // TypeDef 3: RawRefs (Pack=0, Size=24)
        int rawRefsFirstField = ctx.NextFieldRid;
        var fObj = ctx.AddField("Obj", t => t.Object(), 0);
        var fTag = ctx.AddField("Tag", t => t.Int32(), 8);
        var fStr = ctx.AddField("Str", t => t.String(), 16);
        var rawRefs = ctx.Mb.AddTypeDefinition(
            explicitStruct, default, ctx.Mb.GetOrAddString("RawRefs"), ctx.SysValueType,
            MetadataTokens.FieldDefinitionHandle(rawRefsFirstField),
            MetadataTokens.MethodDefinitionHandle(ctx.NextMethodRid));
        ctx.Mb.AddTypeLayout(rawRefs, packingSize: 0, size: 24);

        // TypeDef 4: RawIlCases
        int casesFirstMethod = ctx.NextMethodRid;

        // 1. Control(int x) => x ^ 0x2468
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadArgument(0);
            il.LoadConstantI4(0x2468);
            il.OpCode(ILOpCode.Xor);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("Control", ctx.Il.AddMethodBody(il, maxStack: 4));
        }

        // 2. UnboxMutate(int x): raw IL `unbox` (0x79) + in-place stfld + `unbox.any` (0xA5)
        {
            var locBlob = new BlobBuilder();
            var loc = new BlobEncoder(locBlob).LocalVariableSignature(3);
            loc.AddVariable().Type().Type(rawUnion, isValueType: true);
            loc.AddVariable().Type().Object();
            loc.AddVariable().Type().Type(rawUnion, isValueType: true);
            var locSig = ctx.Mb.AddStandaloneSignature(ctx.Mb.GetOrAddBlob(locBlob));

            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            // loc0.A = x; loc0.B = x + 5; loc0.C = x + 9;
            il.LoadLocalAddress(0); il.LoadArgument(0); il.OpCode(ILOpCode.Stfld); il.Token(fA);
            il.LoadLocalAddress(0); il.LoadArgument(0); il.LoadConstantI4(5); il.OpCode(ILOpCode.Add); il.OpCode(ILOpCode.Stfld); il.Token(fB);
            il.LoadLocalAddress(0); il.LoadArgument(0); il.LoadConstantI4(9); il.OpCode(ILOpCode.Add); il.OpCode(ILOpCode.Stfld); il.Token(fC);
            // loc1 = box RawUnion (loc0)
            il.LoadLocal(0); il.OpCode(ILOpCode.Box); il.Token(rawUnion); il.StoreLocal(1);
            // raw IL `unbox RawUnion` (0x79) -> mutate B += 13 in-place
            il.LoadLocal(1); il.OpCode(ILOpCode.Unbox); il.Token(rawUnion);
            il.OpCode(ILOpCode.Dup);
            il.OpCode(ILOpCode.Ldfld); il.Token(fB);
            il.LoadConstantI4(13); il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Stfld); il.Token(fB);
            // loc2 = unbox.any RawUnion (loc1)
            il.LoadLocal(1); il.OpCode(ILOpCode.Unbox_any); il.Token(rawUnion); il.StoreLocal(2);
            // return ((loc2.A * 31) + loc2.B) * 31 + loc2.C
            il.LoadLocalAddress(2); il.OpCode(ILOpCode.Ldfld); il.Token(fA);
            il.LoadConstantI4(31); il.OpCode(ILOpCode.Mul);
            il.LoadLocalAddress(2); il.OpCode(ILOpCode.Ldfld); il.Token(fB);
            il.OpCode(ILOpCode.Add);
            il.LoadConstantI4(31); il.OpCode(ILOpCode.Mul);
            il.LoadLocalAddress(2); il.OpCode(ILOpCode.Ldfld); il.Token(fC);
            il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("UnboxMutate", ctx.Il.AddMethodBody(il, maxStack: 8, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        // 3. CopyObjAndInitObj(int x): raw IL `cpobj` (0x70) + `initobj` (0xFE 0x15)
        {
            var locBlob = new BlobBuilder();
            var loc = new BlobEncoder(locBlob).LocalVariableSignature(2);
            loc.AddVariable().Type().Type(rawUnion, isValueType: true);
            loc.AddVariable().Type().Type(rawUnion, isValueType: true);
            var locSig = ctx.Mb.AddStandaloneSignature(ctx.Mb.GetOrAddBlob(locBlob));

            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            // src.F = (float)(x & 0x7FFF) + 0.5f; src.B = x ^ 7; src.C = x + 3;
            il.LoadLocalAddress(0);
            il.LoadArgument(0); il.LoadConstantI4(0x7FFF); il.OpCode(ILOpCode.And);
            il.OpCode(ILOpCode.Conv_r4); il.LoadConstantR4(0.5f); il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Stfld); il.Token(fF);
            il.LoadLocalAddress(0); il.LoadArgument(0); il.LoadConstantI4(7); il.OpCode(ILOpCode.Xor); il.OpCode(ILOpCode.Stfld); il.Token(fB);
            il.LoadLocalAddress(0); il.LoadArgument(0); il.LoadConstantI4(3); il.OpCode(ILOpCode.Add); il.OpCode(ILOpCode.Stfld); il.Token(fC);
            // cpobj RawUnion (dest=&loc1, src=&loc0)
            il.LoadLocalAddress(1); il.LoadLocalAddress(0); il.OpCode(ILOpCode.Cpobj); il.Token(rawUnion);
            // initobj RawUnion (&loc0)
            il.LoadLocalAddress(0); il.OpCode(ILOpCode.Initobj); il.Token(rawUnion);
            // return ((loc1.A * 31 + loc1.B) * 31 + loc1.C) + loc0.A + loc0.B + loc0.C
            il.LoadLocalAddress(1); il.OpCode(ILOpCode.Ldfld); il.Token(fA);
            il.LoadConstantI4(31); il.OpCode(ILOpCode.Mul);
            il.LoadLocalAddress(1); il.OpCode(ILOpCode.Ldfld); il.Token(fB);
            il.OpCode(ILOpCode.Add);
            il.LoadConstantI4(31); il.OpCode(ILOpCode.Mul);
            il.LoadLocalAddress(1); il.OpCode(ILOpCode.Ldfld); il.Token(fC);
            il.OpCode(ILOpCode.Add);
            il.LoadLocalAddress(0); il.OpCode(ILOpCode.Ldfld); il.Token(fA); il.OpCode(ILOpCode.Add);
            il.LoadLocalAddress(0); il.OpCode(ILOpCode.Ldfld); il.Token(fB); il.OpCode(ILOpCode.Add);
            il.LoadLocalAddress(0); il.OpCode(ILOpCode.Ldfld); il.Token(fC); il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("CopyObjAndInitObj", ctx.Il.AddMethodBody(il, maxStack: 8, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        // 4. SizeOfExplicit(int x): raw IL `sizeof` (0xFE 0x1C) on scalar & ref-bearing explicit structs
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Sizeof); il.Token(rawUnion);
            il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Sizeof); il.Token(rawRefs);
            il.LoadConstantI4(100); il.OpCode(ILOpCode.Mul);
            il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("SizeOfExplicit", ctx.Il.AddMethodBody(il, maxStack: 6));
        }

        // 5. UnboxRefStruct(int x): raw IL `unbox` (0x79) on reference-bearing explicit struct
        {
            var locBlob = new BlobBuilder();
            var loc = new BlobEncoder(locBlob).LocalVariableSignature(3);
            loc.AddVariable().Type().Type(rawRefs, isValueType: true);
            loc.AddVariable().Type().Object();
            loc.AddVariable().Type().Type(rawRefs, isValueType: true);
            var locSig = ctx.Mb.AddStandaloneSignature(ctx.Mb.GetOrAddBlob(locBlob));

            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadLocalAddress(0); il.LoadArgument(0); il.OpCode(ILOpCode.Stfld); il.Token(fTag);
            il.LoadLocalAddress(0); il.LoadString(ctx.Mb.GetOrAddUserString("raw-unbox")); il.OpCode(ILOpCode.Stfld); il.Token(fStr);
            il.LoadLocal(0); il.OpCode(ILOpCode.Box); il.Token(rawRefs); il.StoreLocal(1);
            il.LoadLocal(1); il.OpCode(ILOpCode.Unbox); il.Token(rawRefs);
            il.LoadArgument(0); il.LoadConstantI4(17); il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Stfld); il.Token(fTag);
            il.LoadLocal(1); il.OpCode(ILOpCode.Unbox_any); il.Token(rawRefs); il.StoreLocal(2);
            il.LoadLocalAddress(2); il.OpCode(ILOpCode.Ldfld); il.Token(fTag);
            il.LoadConstantI4(31); il.OpCode(ILOpCode.Mul);
            il.LoadLocalAddress(2); il.OpCode(ILOpCode.Ldfld); il.Token(fStr);
            il.OpCode(ILOpCode.Callvirt); il.Token(ctx.StrGetLength);
            il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("UnboxRefStruct", ctx.Il.AddMethodBody(il, maxStack: 8, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        // 6. UnboxFaults(int x): raw IL `unbox` NullReferenceException + InvalidCastException
        {
            var locBlob = new BlobBuilder();
            var loc = new BlobEncoder(locBlob).LocalVariableSignature(3);
            loc.AddVariable().Type().Int32(); // 0: flags
            loc.AddVariable().Type().Type(rawRefs, isValueType: true); // 1: r
            loc.AddVariable().Type().Object(); // 2: boxed
            var locSig = ctx.Mb.AddStandaloneSignature(ctx.Mb.GetOrAddBlob(locBlob));

            var code = new BlobBuilder();
            var flow = new ControlFlowBuilder();
            var il = new InstructionEncoder(code, flow);

            var try1Start = il.DefineLabel();
            var try1End = il.DefineLabel();
            var catch1Start = il.DefineLabel();
            var catch1End = il.DefineLabel();
            var after1 = il.DefineLabel();

            var try2Start = il.DefineLabel();
            var try2End = il.DefineLabel();
            var catch2Start = il.DefineLabel();
            var catch2End = il.DefineLabel();
            var after2 = il.DefineLabel();

            // try { unbox RawUnion (null); } catch (NullReferenceException) { flags |= 1; }
            il.MarkLabel(try1Start);
            il.OpCode(ILOpCode.Ldnull);
            il.OpCode(ILOpCode.Unbox); il.Token(rawUnion);
            il.OpCode(ILOpCode.Pop);
            il.Branch(ILOpCode.Leave, after1);
            il.MarkLabel(try1End);
            il.MarkLabel(catch1Start);
            il.OpCode(ILOpCode.Pop);
            il.LoadLocal(0); il.LoadConstantI4(1); il.OpCode(ILOpCode.Or); il.StoreLocal(0);
            il.Branch(ILOpCode.Leave, after1);
            il.MarkLabel(catch1End);
            flow.AddCatchRegion(try1Start, try1End, catch1Start, catch1End, ctx.SysNre);
            il.MarkLabel(after1);

            // loc2 = box RawRefs (loc1); try { unbox RawUnion (loc2); } catch (InvalidCastException) { flags |= 2; }
            il.LoadLocal(1); il.OpCode(ILOpCode.Box); il.Token(rawRefs); il.StoreLocal(2);
            il.MarkLabel(try2Start);
            il.LoadLocal(2);
            il.OpCode(ILOpCode.Unbox); il.Token(rawUnion);
            il.OpCode(ILOpCode.Pop);
            il.Branch(ILOpCode.Leave, after2);
            il.MarkLabel(try2End);
            il.MarkLabel(catch2Start);
            il.OpCode(ILOpCode.Pop);
            il.LoadLocal(0); il.LoadConstantI4(2); il.OpCode(ILOpCode.Or); il.StoreLocal(0);
            il.Branch(ILOpCode.Leave, after2);
            il.MarkLabel(catch2End);
            flow.AddCatchRegion(try2Start, try2End, catch2Start, catch2End, ctx.SysIce);
            il.MarkLabel(after2);

            il.LoadArgument(0);
            il.LoadLocal(0);
            il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("UnboxFaults", ctx.Il.AddMethodBody(il, maxStack: 6, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        ctx.Mb.AddTypeDefinition(
            TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit,
            default, ctx.Mb.GetOrAddString("RawIlCases"), ctx.SysObject,
            MetadataTokens.FieldDefinitionHandle(ctx.NextFieldRid),
            MetadataTokens.MethodDefinitionHandle(casesFirstMethod));

        ctx.WriteTo(path, new Guid("11111111-2222-3333-4444-555555555502"));
    }

    private static void EmitIllegalMeta(string path)
    {
        var ctx = new BuilderCtx("IllegalMeta", new Guid("22222222-3333-4444-5555-666666666601"));
        const TypeAttributes explicitStruct =
            TypeAttributes.Public | TypeAttributes.ExplicitLayout | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit;

        int badCount = 0;
        TypeDefinitionHandle AddBadStruct(string name, Action<TypeDefinitionHandle> buildFields,
            (ushort pack, uint size)? classLayout = null, bool cyclic = false)
        {
            int firstField = ctx.NextFieldRid;
            int predictedRow = 2 + badCount;
            badCount++;
            var selfHandle = MetadataTokens.TypeDefinitionHandle(predictedRow);
            if (cyclic)
            {
                ctx.AddField("Self", t => t.Type(selfHandle, isValueType: true), 0);
            }
            else
            {
                buildFields(selfHandle);
            }
            var td = ctx.Mb.AddTypeDefinition(
                explicitStruct, default, ctx.Mb.GetOrAddString(name), ctx.SysValueType,
                MetadataTokens.FieldDefinitionHandle(firstField),
                MetadataTokens.MethodDefinitionHandle(ctx.NextMethodRid));
            if (td != selfHandle)
                throw new InvalidOperationException($"Predicted row mismatch for {name}");
            if (classLayout.HasValue)
                ctx.Mb.AddTypeLayout(td, classLayout.Value.pack, classLayout.Value.size);
            return td;
        }

        var tNegOffset = AddBadStruct("NegFieldOffset", _ =>
            ctx.AddField("A", t => t.Int32(), unchecked((int)0xFFFFFFFFu)));
        var tSignBitOffset = AddBadStruct("SignBitFieldOffset", _ =>
            ctx.AddField("A", t => t.Int32(), unchecked((int)0x80000000u)));
        var tOverflowOffset = AddBadStruct("OverflowFieldOffset", _ =>
            ctx.AddField("A", t => t.Int64(), 0x7FFFFFFC));
        var tNegClassSize = AddBadStruct("NegClassSize", _ =>
            ctx.AddField("A", t => t.Int32(), 0), (1, 0xFFFFFFFFu));
        var tOverflowClassSize = AddBadStruct("OverflowClassSize", _ =>
            ctx.AddField("A", t => t.Int32(), 0), (1, 0x80000000u));
        var tBadPacking = AddBadStruct("BadPackingSize", _ =>
            ctx.AddField("A", t => t.Int32(), 0), (3, 8u));
        var tMissingLayout = AddBadStruct("MissingFieldLayout", _ =>
            ctx.AddField("A", t => t.Int32(), null));
        int dupFieldARid = 0;
        int dupFieldBRid = 0;
        var tDuplicateLayout = AddBadStruct("DuplicateFieldLayout", _ =>
        {
            var fa = ctx.AddField("A", t => t.Int32(), 0x11223344);
            var fb = ctx.AddField("B", t => t.Int32(), 0x55667788);
            dupFieldARid = MetadataTokens.GetRowNumber(fa);
            dupFieldBRid = MetadataTokens.GetRowNumber(fb);
        });
        var tCyclic = AddBadStruct("CyclicExplicit", _ => { }, null, cyclic: true);

        int casesFirstMethod = ctx.NextMethodRid;

        // Control(int x) => x ^ 0x4242
        {
            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadArgument(0);
            il.LoadConstantI4(0x4242);
            il.OpCode(ILOpCode.Xor);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod("Control", ctx.Il.AddMethodBody(il, maxStack: 4));
        }

        void AddRefuser(string methodName, TypeDefinitionHandle badType)
        {
            var locBlob = new BlobBuilder();
            new BlobEncoder(locBlob).LocalVariableSignature(1).AddVariable().Type().Type(badType, isValueType: true);
            var locSig = ctx.Mb.AddStandaloneSignature(ctx.Mb.GetOrAddBlob(locBlob));

            var code = new BlobBuilder();
            var il = new InstructionEncoder(code);
            il.LoadLocalAddress(0);
            il.OpCode(ILOpCode.Initobj); il.Token(badType);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            ctx.AddIntMethod(methodName, ctx.Il.AddMethodBody(il, maxStack: 4, localVariablesSignature: locSig, attributes: MethodBodyAttributes.InitLocals));
        }

        AddRefuser("RefuseNegFieldOffset", tNegOffset);
        AddRefuser("RefuseSignBitFieldOffset", tSignBitOffset);
        AddRefuser("RefuseOverflowFieldOffset", tOverflowOffset);
        AddRefuser("RefuseNegClassSize", tNegClassSize);
        AddRefuser("RefuseOverflowClassSize", tOverflowClassSize);
        AddRefuser("RefuseBadPackingSize", tBadPacking);
        AddRefuser("RefuseMissingFieldLayout", tMissingLayout);
        AddRefuser("RefuseDuplicateFieldLayout", tDuplicateLayout);
        AddRefuser("RefuseCyclicExplicit", tCyclic);

        ctx.Mb.AddTypeDefinition(
            TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed | TypeAttributes.BeforeFieldInit,
            default, ctx.Mb.GetOrAddString("IllegalMetaCases"), ctx.SysObject,
            MetadataTokens.FieldDefinitionHandle(ctx.NextFieldRid),
            MetadataTokens.MethodDefinitionHandle(casesFirstMethod));

        byte[] peBytes = ctx.ToBytes(new Guid("22222222-3333-4444-5555-666666666602"));
        byte[] needle = {
            0x44, 0x33, 0x22, 0x11, (byte)(dupFieldARid & 0xFF), (byte)(dupFieldARid >> 8),
            0x88, 0x77, 0x66, 0x55, (byte)(dupFieldBRid & 0xFF), (byte)(dupFieldBRid >> 8),
        };
        int found = -1;
        for (int i = 0; i <= peBytes.Length - needle.Length; i++)
        {
            bool match = true;
            for (int j = 0; j < needle.Length; j++)
            {
                if (peBytes[i + j] != needle[j]) { match = false; break; }
            }
            if (match)
            {
                if (found >= 0) throw new InvalidOperationException("Ambiguous FieldLayout needle");
                found = i;
            }
        }
        if (found < 0) throw new InvalidOperationException("FieldLayout needle not found");
        // Set first row offset=0 (rid=A), second row offset=4 (rid=A -> duplicate FieldLayout!)
        peBytes[found + 0] = 0; peBytes[found + 1] = 0; peBytes[found + 2] = 0; peBytes[found + 3] = 0;
        peBytes[found + 6] = 4; peBytes[found + 7] = 0; peBytes[found + 8] = 0; peBytes[found + 9] = 0;
        peBytes[found + 10] = (byte)(dupFieldARid & 0xFF);
        peBytes[found + 11] = (byte)(dupFieldARid >> 8);
        File.WriteAllBytes(path, peBytes);
    }

    public static void Main(string[] args)
    {
        string outDir = args.Length > 0 ? args[0] : ".";
        string rawUnboxPath = Path.GetFullPath(Path.Combine(outDir, "RawUnbox.dll"));
        string illegalMetaPath = Path.GetFullPath(Path.Combine(outDir, "IllegalMeta.dll"));
        EmitRawUnbox(rawUnboxPath);
        EmitIllegalMeta(illegalMetaPath);

        // Execute RawUnbox.dll under real .NET 10.0.14 as reference oracle.
        var alc1 = new AssemblyLoadContext("raw-unbox", isCollectible: true);
        try
        {
            var asm = alc1.LoadFromAssemblyPath(rawUnboxPath);
            var type = asm.GetType("RawIlCases", throwOnError: true)!;
            string[] names = { "Control", "UnboxMutate", "CopyObjAndInitObj", "SizeOfExplicit", "UnboxRefStruct", "UnboxFaults" };
            using var writer = new StreamWriter(Path.Combine(outDir, "raw_unbox.tsv"));
            foreach (var name in names)
            {
                var mi = type.GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
                writer.Write("RawIlCases\t" + name);
                foreach (int x in Inputs)
                    writer.Write("\t" + (int)mi.Invoke(null, new object[] { x })!);
                writer.Write("\n");
            }
        }
        finally
        {
            alc1.Unload();
        }

        // Verify IllegalMeta.dll Control succeeds and every malformed type faults under .NET 10.0.14.
        var alc2 = new AssemblyLoadContext("illegal-meta", isCollectible: true);
        try
        {
            var asm = alc2.LoadFromAssemblyPath(illegalMetaPath);
            var type = asm.GetType("IllegalMetaCases", throwOnError: true)!;
            var ctrl = type.GetMethod("Control", BindingFlags.Public | BindingFlags.Static)!;
            if ((int)ctrl.Invoke(null, new object[] { 42 })! != (42 ^ 0x4242))
                throw new Exception("IllegalMeta Control mismatch");
            string[] bads = {
                "RefuseNegFieldOffset", "RefuseSignBitFieldOffset", "RefuseOverflowFieldOffset",
                "RefuseNegClassSize", "RefuseOverflowClassSize", "RefuseBadPackingSize",
                "RefuseMissingFieldLayout", "RefuseDuplicateFieldLayout", "RefuseCyclicExplicit"
            };
            foreach (var name in bads)
            {
                var mi = type.GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
                bool faulted = false;
                string kind = "";
                try
                {
                    mi.Invoke(null, new object[] { 0 });
                }
                catch (TargetInvocationException tie) when (tie.InnerException is TypeLoadException or BadImageFormatException or OutOfMemoryException)
                {
                    faulted = true;
                    kind = tie.InnerException.GetType().Name;
                }
                catch (Exception ex) when (ex is TypeLoadException or BadImageFormatException or OutOfMemoryException)
                {
                    faulted = true;
                    kind = ex.GetType().Name;
                }
                if (!faulted)
                    throw new Exception($"Expected .NET 10.0.14 to reject {name}");
                Console.WriteLine($"ORACLE_REJECT\t{name}\t{kind}");
            }
        }
        finally
        {
            alc2.Unload();
        }
    }
}
