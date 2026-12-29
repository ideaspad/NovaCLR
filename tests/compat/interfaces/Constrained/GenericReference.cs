using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

static class GenericReference
{
    private static MethodInfo Helper(string name) =>
        typeof(GenericCases).GetMethod(name, BindingFlags.NonPublic | BindingFlags.Static)!;

    private static InterfaceImplementationHandle Edge(MetadataReader md, Type child, Type parent)
    {
        var type = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(child.MetadataToken));
        return type.GetInterfaceImplementations().Single(h =>
        {
            var face = md.GetInterfaceImplementation(h).Interface;
            if (face.Kind != HandleKind.TypeSpecification) return false;
            var contract = child.Module.ResolveType(MetadataTokens.GetToken(face), child.GetGenericArguments(), null);
            return contract.IsGenericType && contract.GetGenericTypeDefinition() == parent;
        });
    }

    // The variants keep the MethodSpecs intact. A direct TypeDef operand
    // on constrained. can name a different receiver from the helper's !!0.
    private static byte[] Variant(bool invalid)
    {
        var bytes = File.ReadAllBytes(typeof(GenericCases).Assembly.Location);
        using var pe = new PEReader(new MemoryStream(bytes));
        var md = pe.GetMetadataReader();
        void Replace(TableIndex table, int row, Type replacement)
        {
            if (md.GetTableRowSize(table) != 4)
                throw new InvalidDataException("Expected small metadata indices");
            int offset = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(table) + 4 * (row - 1) + 2;
            var coded = checked((ushort)((replacement.MetadataToken & 0xffffff) << 2));
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(offset), coded);
        }
        void ReplaceMarker(Type receiver, Type branch)
        {
            var type = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(receiver.MetadataToken));
            var row = type.GetInterfaceImplementations().Single(h =>
                MetadataTokens.GetToken(md.GetInterfaceImplementation(h).Interface) == typeof(IMarker).MetadataToken);
            Replace(TableIndex.InterfaceImpl, MetadataTokens.GetRowNumber(row), branch);
        }
        int TinyBody(MethodInfo site)
        {
            var definition = md.GetMethodDefinition((MethodDefinitionHandle)MetadataTokens.Handle(site.MetadataToken));
            var code = site.GetMethodBody()!.GetILAsByteArray()!;
            var section = pe.PEHeaders.SectionHeaders.Single(s =>
                definition.RelativeVirtualAddress >= s.VirtualAddress &&
                definition.RelativeVirtualAddress - s.VirtualAddress < s.SizeOfRawData);
            var location = section.PointerToRawData + definition.RelativeVirtualAddress - section.VirtualAddress;
            if ((bytes[location] & 3) != 2 || !bytes.AsSpan(location + 1, code.Length).SequenceEqual(code))
                throw new InvalidDataException("Expected tiny static virtual call");
            return location + 1;
        }

        // Only the direct receiver traverses ICheckedShift in StaticConcrete.
        // Valid and invalid variants share this exact call instruction.
        var tagged = TinyBody(Helper("ShiftTagged"));
        BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(tagged + 3), typeof(DeepShift).MetadataToken);
        if (invalid)
        {
            // Keep the constrained type and method arguments. Redirect just
            // one call to the same default slot on an unimplemented closure.
            var otherCode = Helper("ShiftByte").GetMethodBody()!.GetILAsByteArray()!;
            otherCode.AsSpan(8, 4).CopyTo(bytes.AsSpan(TinyBody(Helper("ShiftSigned")) + 8));

            var method = md.GetMethodDefinition((MethodDefinitionHandle)MetadataTokens.Handle(Helper("Read").MetadataToken));
            var parameter = md.GetGenericParameter(method.GetGenericParameters().Single());
            var row = parameter.GetConstraints().Single(h =>
                MetadataTokens.GetToken(md.GetGenericParameterConstraint(h).Type) == typeof(IRoot).MetadataToken);
            Replace(TableIndex.GenericParamConstraint, MetadataTokens.GetRowNumber(row), typeof(IShadow));

            // A forwarding interface with no methods must still satisfy its
            // own constraint. Neither the requested slot nor its body changes.
            var guard = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(ICheckedShift<>).MetadataToken));
            var bound = md.GetGenericParameter(guard.GetGenericParameters().Single()).GetConstraints().Single();
            if (MetadataTokens.GetToken(md.GetGenericParameterConstraint(bound).Type) != typeof(ITag).MetadataToken)
                throw new InvalidDataException("Expected the forwarding interface constraint");
            Replace(TableIndex.GenericParamConstraint, MetadataTokens.GetRowNumber(bound), typeof(IShadow));

            // The UInt32 overload has the same normalized stack type but a different CLI signature.
            var receiver = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(StaticValue).MetadataToken));
            var mapping = receiver.GetMethodImplementations().Single();
            if (md.GetTableRowSize(TableIndex.MethodImpl) != 6 ||
                MetadataTokens.GetToken(md.GetMethodImplementation(mapping).MethodDeclaration) !=
                    typeof(IStatic).GetMethod("Read")!.MetadataToken)
                throw new InvalidDataException("Unexpected static interface mapping");
            int body = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MethodImpl)
                + 6 * (MetadataTokens.GetRowNumber(mapping) - 1) + 2;
            // Cross-wire two MethodImpl rows whose raw I4/U4 signatures
            // would be indistinguishable after stack projection.
            var arithmetic = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(SignedOps).MetadataToken));
            var signed = typeof(SignedOps).GetMethod("Add")!;
            var arithmeticRows = arithmetic.GetMethodImplementations().ToArray();
            if (arithmeticRows.Length != 2) throw new InvalidDataException("Expected signed and unsigned slots");
            var unsignedRow = arithmeticRows.Single(h =>
                MetadataTokens.GetToken(md.GetMethodImplementation(h).MethodBody) != signed.MetadataToken);
            var wrongBody = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MethodImpl)
                + 6 * (MetadataTokens.GetRowNumber(unsignedRow) - 1) + 2;
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(wrongBody),
                checked((ushort)((signed.MetadataToken & 0xffffff) << 1)));

            // Keep both closed parents and their MemberRefs intact. Point the
            // Int32 declaration at the UInt32 body on the same ordinary interface.
            var math = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(IVoiceMath).MetadataToken));
            var rows = math.GetMethodImplementations().ToArray();
            MethodImplementationHandle For(Type face) => rows.Single(implRow =>
            {
                var slot = md.GetMethodImplementation(implRow).MethodDeclaration;
                return typeof(IVoiceMath).Module.ResolveMethod(MetadataTokens.GetToken(slot)) == face.GetMethod("Add");
            });
            var signedSlot = For(typeof(IArithmetic<int>));
            var unsignedBody = md.GetMethodImplementation(For(typeof(IArithmetic<uint>))).MethodBody;
            if (rows.Length != 2 || unsignedBody.Kind != HandleKind.MethodDefinition)
                throw new InvalidDataException("Expected two concrete arithmetic bodies");
            int signedBody = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MethodImpl)
                + 6 * (MetadataTokens.GetRowNumber(signedSlot) - 1) + 2;
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(signedBody),
                checked((ushort)(MetadataTokens.GetRowNumber(unsignedBody) << 1)));

            var wrong = typeof(StaticValue).GetMethod("Read", [typeof(uint)])!;
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(body), checked((ushort)((wrong.MetadataToken & 0xffffff) << 1)));

            // A derived interface must reuse its base slot, unlike a class implementation.
            var callback = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(ICallback).MetadataToken));
            var external = callback.GetMethodImplementations().Select(h => md.GetMethodImplementation(h))
                .Single(m => m.MethodDeclaration.Kind == HandleKind.MemberReference);
            var implementation = (MethodDefinitionHandle)external.MethodBody;
            var attributes = md.GetMethodDefinition(implementation).Attributes;
            if ((attributes & MethodAttributes.NewSlot) != 0)
                throw new InvalidDataException("Expected an explicit interface override");
            int flags = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MethodDef)
                + md.GetTableRowSize(TableIndex.MethodDef) * (MetadataTokens.GetRowNumber(implementation) - 1) + 6;
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(flags), (ushort)(attributes | MethodAttributes.NewSlot));
        }
        else
        {
            // VoiceFork retains its ordinary default but now has two
            // incomparable implementations of the closed static slot.
            var voice = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(VoiceFork).MetadataToken));
            var tag = voice.GetInterfaceImplementations().Single(h =>
                MetadataTokens.GetToken(md.GetInterfaceImplementation(h).Interface) == typeof(ITag).MetadataToken);
            Replace(TableIndex.InterfaceImpl, MetadataTokens.GetRowNumber(tag), typeof(IVoicePeer));

            ReplaceMarker(typeof(Split), typeof(ISide));
            ReplaceMarker(typeof(Removed), typeof(IEraser));

            // Remove only the redundant direct link to IRedirect<T>.
            // IThirdShift<T> still reaches it through IUpperRedirect<T>.
            var transitive = Edge(md, typeof(IThirdShift<>), typeof(IRedirect<>));
            Replace(TableIndex.InterfaceImpl, MetadataTokens.GetRowNumber(transitive), typeof(ITag));

            // C# rejects incomparable overrides. Exchange only a marker
            // InterfaceImpl for a real sibling on the compiled receiver.
            var fork = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(ForkShift).MetadataToken));
            var marker = fork.GetInterfaceImplementations().Single(h =>
                MetadataTokens.GetToken(md.GetInterfaceImplementation(h).Interface) == typeof(ITag).MetadataToken);
            var winner = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(ExplicitShift).MetadataToken));
            var module = typeof(GenericCases).Module;
            var sibling = winner.GetInterfaceImplementations().Select(h => md.GetInterfaceImplementation(h).Interface)
                .Single(h => module.ResolveType(MetadataTokens.GetToken(h)) == typeof(IOtherShift<int>));
            if (sibling.Kind != HandleKind.TypeSpecification) throw new InvalidDataException("Expected constructed sibling");
            var offset = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.InterfaceImpl)
                + 4 * (MetadataTokens.GetRowNumber(marker) - 1) + 2;
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(offset),
                checked((ushort)((MetadataTokens.GetRowNumber(sibling) << 2) | 2)));
        }
        return bytes;
    }

    // Keep the MethodImpl and both bodies intact. The declaration must have
    // a provably distinct owner and a matching signature after substitution.
    private static byte[] InvalidDeclaration(bool signature)
    {
        var bytes = File.ReadAllBytes(typeof(GenericCases).Assembly.Location);
        using var pe = new PEReader(new MemoryStream(bytes));
        var md = pe.GetMetadataReader();
        var receiver = md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(Comparable).MetadataToken));
        var declaration = receiver.GetMethodImplementations()
            .Select(h => md.GetMethodImplementation(h).MethodDeclaration)
            .Single(h => h.Kind == HandleKind.MemberReference);
        var member = md.GetMemberReference((MemberReferenceHandle)declaration);
        if (member.Parent.Kind != HandleKind.TypeSpecification || md.GetTableRowSize(TableIndex.MemberRef) != 6)
            throw new InvalidDataException("Expected a constructed generic interface and small indices");
        int offset = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MemberRef)
            + 6 * (MetadataTokens.GetRowNumber(declaration) - 1);
        var read = md.GetMethodDefinition((MethodDefinitionHandle)MetadataTokens.Handle(typeof(IRoot).GetMethod("Read")!.MetadataToken));
        int replacement = signature ? MetadataTokens.GetHeapOffset(read.Signature) : (typeof(IRoot).MetadataToken & 0xffffff) << 3;
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(offset + (signature ? 4 : 0)), checked((ushort)replacement));

        // Cross-wire an override to a different interface's private body.
        // The slot, signature and owner of the MethodImpl row do not change.
        MethodImplementationHandle Mapping(Type face) =>
            md.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(face.MetadataToken))
                .GetMethodImplementations().Single();
        var redirect = Mapping(typeof(IRedirect<>));
        var other = md.GetMethodImplementation(Mapping(typeof(IOtherShift<>)));
        if (other.MethodBody.Kind != HandleKind.MethodDefinition || md.GetTableRowSize(TableIndex.MethodImpl) != 6)
            throw new InvalidDataException("Expected a local static MethodImpl");
        int implementation = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MethodImpl)
            + 6 * (MetadataTokens.GetRowNumber(redirect) - 1) + 2;
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(implementation),
            checked((ushort)(MetadataTokens.GetRowNumber(other.MethodBody) << 1)));
        if (md.GetTableRowSize(TableIndex.InterfaceImpl) != 4)
            throw new InvalidDataException("Expected small interface indices");
        int EdgeOffset(InterfaceImplementationHandle edge) =>
            pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.InterfaceImpl)
                + 4 * (MetadataTokens.GetRowNumber(edge) - 1) + 2;

        // The abstract slot remains listed on the receiver, without any
        // concrete implementation. Invoking the abstract IL is never valid.
        var missing = Edge(md, typeof(SimpleScale), typeof(IScaleBase<>));
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(EdgeOffset(missing)),
            checked((ushort)((typeof(ITag).MetadataToken & 0xffffff) << 2)));

        // Close a cycle on the generic bridge using an existing open TypeSpec.
        var bridge = Edge(md, typeof(IScaleBridge<>), typeof(IScaleBase<>));
        var top = Edge(md, typeof(IScaleLeaf<>), typeof(IScaleTop<>));
        bytes.AsSpan(EdgeOffset(top), 2).CopyTo(bytes.AsSpan(EdgeOffset(bridge)));
        return bytes;
    }

    private static void VerifyHelper(string name, Type face, string slot, Type argument)
    {
        var helper = Helper(name);
        var il = helper.GetMethodBody()!.GetILAsByteArray()!;
        var prefix = new byte[] {0x0f, 0, 3, 0xfe, 0x16};
        if (!helper.IsGenericMethodDefinition || il.Length != 15 || !il.AsSpan(0, 5).SequenceEqual(prefix) ||
            il[9] != 0x6f || il[14] != 0x2a)
            throw new InvalidDataException($"Unexpected helper {name} {Convert.ToHexString(il)}");
        int spec = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(5));
        int method = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(10));
        if ((spec >> 24) != 0x1b || helper.Module.ResolveType(spec, null, [argument]) != argument ||
            helper.Module.ResolveMethod(method) != face.GetMethod(slot))
            throw new InvalidDataException($"Wrong constraint or slot in {name}");
    }

    public static string Run()
    {
        VerifyHelper("Read", typeof(IRoot), "Read", typeof(Separate));
        VerifyHelper("Shadow", typeof(IShadow), "Read", typeof(Compound));
        VerifyHelper("Forward", typeof(IRoot), "Forward", typeof(Diamond));
        var helper = Helper("StaticRead");
        var il = helper.GetMethodBody()!.GetILAsByteArray()!;
        if (il.Length != 13 || !il.AsSpan(0, 3).SequenceEqual(new byte[] {2, 0xfe, 0x16}) ||
            il[7] != 0x28 || il[12] != 0x2a ||
            helper.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(3)), null, [typeof(StaticValue)]) != typeof(StaticValue) ||
            helper.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(8))) != typeof(IStatic).GetMethod("Read"))
            throw new InvalidDataException("Expected constrained. !!0 call IStatic.Read");
        // Resolve the generic owner after substituting !!0. Verify the actual
        // MemberRef, rather than assuming the C# source emitted this prefix.
        foreach (var (name, receiver, face) in new[] {
            ("AddSigned", typeof(SignedOps), typeof(IArithmetic<int>)),
            ("AddUnsigned", typeof(SignedOps), typeof(IArithmetic<uint>)),
            ("AddSelf", typeof(PairOps), typeof(IArithmetic<PairOps>)) })
        {
            var bridge = Helper(name);
            var code = bridge.GetMethodBody()!.GetILAsByteArray()!;
            int at = code.Length - 12;
            if (at < 0 || code[at] != 0xfe || code[at + 1] != 0x16 || code[at + 6] != 0x28 || code[^1] != 0x2a ||
                code[at + 10] != 0x0a ||
                bridge.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(at + 2)), null, [receiver]) != receiver ||
                bridge.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(at + 7)), null, [receiver]) != face.GetMethod("Add"))
                throw new InvalidDataException($"Unexpected constrained static MemberRef in {name}");
        }
        foreach (var (name, receiver, face) in new[] {
            ("FromRoot", typeof(TwiceLifted), typeof(IShift<int>)),
            ("FromParent", typeof(Lifted), typeof(IShift<int>)),
            ("ShiftTagged", typeof(PlainShift), typeof(IShift<TaggedValue>)),
            ("ShiftSigned", typeof(DualShift), typeof(IShift<int>)),
            ("ShiftUnsigned", typeof(DualShift), typeof(IShift<uint>)),
            ("ShiftByte", typeof(ThirdShift), typeof(IShift<byte>)) })
        {
            var site = Helper(name);
            var code = site.GetMethodBody()!.GetILAsByteArray()!;
            var slot = face.GetMethod("Shift")!;
            if (!slot.IsStatic || !slot.IsVirtual || slot.IsAbstract || slot.GetMethodBody() == null ||
                code.Length != 13 || code[1] != 0xfe || code[2] != 0x16 || code[7] != 0x28 || code[11] != 0x0a ||
                site.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(3)), null, [receiver]) != receiver ||
                site.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(8)), null, [receiver]) != slot)
                throw new InvalidDataException($"Expected constrained static virtual slot in {name}");
        }
        var scale = Helper("ScaleValue");
        var scaleCode = scale.GetMethodBody()!.GetILAsByteArray()!;
        var scaleSlot = typeof(IScale<int>).GetMethod("Scale")!;
        if (!scaleSlot.IsStatic || !scaleSlot.IsAbstract || scaleSlot.GetMethodBody() != null ||
            scaleCode.Length != 13 || scaleCode[1] != 0xfe || scaleCode[2] != 0x16 || scaleCode[7] != 0x28 ||
            scale.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(scaleCode.AsSpan(8))) != scaleSlot)
            throw new InvalidDataException("Expected constrained static abstract MemberRef");
        // One helper must actually contain three constrained sites, the
        // closed static MemberRef followed by two ordinary virtual slots.
        var voice = Helper("Voice");
        var calls = voice.GetMethodBody()!.GetILAsByteArray()!;
        var expectedSlots = new[] { scaleSlot, typeof(IVoice).GetMethod("Read")!, typeof(IVoice).GetMethod("Relay")! };
        int seen = 0;
        for (int at = 0; at + 11 <= calls.Length; ++at)
        {
            if (calls[at] != 0xfe || calls[at + 1] != 0x16) continue;
            var receiver = BinaryPrimitives.ReadInt32LittleEndian(calls.AsSpan(at + 2));
            var member = BinaryPrimitives.ReadInt32LittleEndian(calls.AsSpan(at + 7));
            if (seen >= expectedSlots.Length || calls[at + 6] != (seen == 0 ? 0x28 : 0x6f) ||
                voice.Module.ResolveType(receiver, null, [typeof(VoiceLeaf)]) != typeof(VoiceLeaf) ||
                voice.Module.ResolveMethod(member, null, [typeof(VoiceLeaf)]) != expectedSlots[seen])
                throw new InvalidDataException("Unexpected mixed static and instance call");
            ++seen;
            at += 10;
        }
        if (seen != expectedSlots.Length) throw new InvalidDataException("Missing constrained call");
        var pair = Helper("ShiftPair").GetMethodBody()!.GetILAsByteArray()!;
        var sites = Enumerable.Range(0, pair.Length - 10)
            .Where(i => pair[i] == 0xfe && pair[i + 1] == 0x16 && pair[i + 6] == 0x28).ToArray();
        if (sites.Length != 2 || pair.AsSpan(sites[0] + 2, 4).SequenceEqual(pair.AsSpan(sites[1] + 2, 4)) ||
            !pair.AsSpan(sites[0] + 7, 4).SequenceEqual(pair.AsSpan(sites[1] + 7, 4)))
            throw new InvalidDataException("Expected distinct constrained operands invoking one shared MemberRef");
        if (GenericCases.BlendFork(42) != 223 || GenericCases.StaticFork(42) != 89 || GenericCases.StaticRemap(42) != 55)
            throw new InvalidDataException("Expected the derived and remapped interface implementations");
        var variant = Variant(false);
        File.WriteAllBytes("Branches.dll", variant);
        File.WriteAllBytes("InvalidConstraint.dll", Variant(true));
        File.WriteAllBytes("UnknownOwner.dll", InvalidDeclaration(false));
        File.WriteAllBytes("WrongSlot.dll", InvalidDeclaration(true));
        int returns = 0, faults = 0;
        using var writer = new StreamWriter("generic.txt");
        foreach (int index in new[] { 0, 1 })
        {
            bool changed = index != 0;
            var cases = changed ? Assembly.Load(variant).GetType("GenericCases", true)! : typeof(GenericCases);
            if (changed)
            {
                foreach (var name in new[] { "StaticFork", "BlendFork" })
                {
                    var fork = cases.GetMethod(name)!.CreateDelegate<Func<int, int>>();
                    try
                    {
                        fork(42);
                        throw new InvalidDataException($"Expected incomparable static defaults in {name}");
                    }
                    catch (System.Runtime.AmbiguousImplementationException) { }
                }
            }
            foreach (var x in new[] { int.MinValue, 0, 42, int.MaxValue })
            {
                foreach (var name in new[] {"BlendGuard", "BlendCall", "BlendStore", "BlendFinally",
                                            "StaticFilter", "LastFilter", "BlendBase", "BlendLeaf", "BlendPlain", "BlendExplicit", "BlendBoth",
                                            "BlendRelay", "BlendTyped", "BlendMath", "BlendUnsigned",
                                            "StaticDeep", "StaticConcrete", "StaticSplit", "StaticScale", "StaticBridge",
                                            "StaticScaleTop", "StaticScaleWinner", "StaticRemap",
                                            "StaticRedirect", "StaticUpperRedirect", "StaticJoin", "StaticWinner",
                                            "StaticDistinct", "StaticPick", "StaticTwoTargets", "StaticTwoReverse",
                                            "StaticRoot", "StaticMiddle", "StaticParent", "StaticChild", "StaticDefaults", "StaticReverse", "StaticIdentities", "StaticThird",
                                            "StaticSigned", "StaticBoth", "StaticSelf",
                                            "Coexisting", "StaticComparable", "Combined", "BoxedCallback", "StaticPair", "StaticExplicit", "Mixed", "TwoSlots", "Independent", "Nested",
                                            "Callback", "Ambiguous", "Reabstracted", "Catch",
                                            "InheritedBox", "MutableBox"})
                {
                    var invoke = cases.GetMethod(name)!.CreateDelegate<Func<int, int>>();
                    Type? fault = changed && x != 0 ? name switch
                    {
                        "Ambiguous" => typeof(System.Runtime.AmbiguousImplementationException),
                        "Reabstracted" => typeof(EntryPointNotFoundException),
                        _ => null
                    } : null;
                    try
                    {
                        int result = invoke(x);
                        int expected = unchecked(name switch
                        {
                            "BlendGuard" => x < 0 ? 29 : changed ? 37 : x == 0 ? 31 : (84 / x) * 5 + 13,
                            "BlendCall" => changed ? 37 : x == 0 ? 31 : (84 / x) * 5 + 13,
                            "BlendStore" => x == 0 ? 31 : changed ? 37 + 84 / x : (84 / x) * 5 + 13,
                            "BlendFinally" => changed ? x + 11 : 5 * x + 16,
                            "StaticFilter" => changed ? (x > 0 ? 41 : 43) : x + 47,
                            "LastFilter" => x + x,
                            "BlendBase" => 8 * x + 296,
                            "BlendLeaf" => 6 * x + 49,
                            "BlendPlain" => 10 * x + 187,
                            "BlendExplicit" => 6 * x + 111,
                            "BlendBoth" => 3 * x + 37,
                            "BlendRelay" => x + 56,
                            "BlendUnsigned" => 5 * x + 13,
                            "BlendTyped" => 3 * x - 36,
                            "BlendMath" => 11 * x + 260,
                            "StaticDeep" => x - 61,
                            "StaticConcrete" => changed ? x - 61 : x + 13,
                            "StaticSplit" => 3 * x + 33,
                            "StaticScale" or "StaticBridge" => 7 * x,
                            "StaticScaleTop" => 5 * x + 13,
                            "StaticScaleWinner" => x - 19,
                            "StaticRemap" => x + 13,
                            "StaticRedirect" or "StaticUpperRedirect" => x + 47,
                            "StaticJoin" => x + 6,
                            "StaticWinner" => 2 * x - 7,
                            "StaticPick" => 3 * x + 31,
                            "StaticDistinct" => 4 * x + 154,
                            "StaticTwoTargets" => 3 * x + 59,
                            "StaticTwoReverse" => 3 * x + 100,
                            "StaticRoot" => 3 * x + 41,
                            "StaticMiddle" => 2 * x + 3,
                            "StaticParent" => 3 * x - 25,
                            "StaticChild" => 2 * x + 1,
                            "StaticDefaults" => 3 * x - 5,
                            "StaticReverse" => 7 * x + 13,
                            "StaticIdentities" => 2 * x + 1,
                            "StaticThird" => x + 13,
                            "StaticSigned" => x + 9,
                            "StaticBoth" => 2 * x + 35,
                            "StaticSelf" => x - 7,
                            "StaticPair" => x + 2,
                            "StaticExplicit" => x + 11,
                            "Mixed" => x - 7,
                            "TwoSlots" => -1,
                            "Independent" => x + 10,
                            "Coexisting" => x + 37,
                            "StaticComparable" => 3 * x - 23,
                            "Combined" => 2 * x - 7,
                            "BoxedCallback" => x + 90,
                            "InheritedBox" => x + 23,
                            "MutableBox" => 4 * x + 15,
                            "Nested" => 3 * x + 21,
                            "Callback" => -5,
                            "Ambiguous" => x == 0 ? 42 : x + 4,
                            "Reabstracted" => x == 0 ? 43 : x + 2,
                            "Catch" => 5 * x + (changed ? 115 : 15),
                            _ => throw new InvalidDataException(name)
                        });
                        if (fault != null || result != expected)
                            throw new InvalidDataException($"{name}({x}) returned {result}, expected {fault?.Name ?? expected.ToString()}");
                        writer.WriteLine($"{index} {name} {x} {result} ok");
                        ++returns;
                    }
                    catch (Exception error) when (error.GetType() == fault)
                    {
                        writer.WriteLine($"{index} {name} {x} 0 {error.GetType().FullName}");
                        ++faults;
                    }
                }
            }
        }
        if (returns != 458 || faults != 6)
            throw new InvalidDataException("Incomplete generic interface coverage");
        return $"generic={returns} propagated={faults}";
    }
}
