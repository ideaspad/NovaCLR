using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

internal static class Oracle
{
    private sealed class Fixtures(string root, string variant) : AssemblyLoadContext(isCollectible: true)
    {
        protected override Assembly? Load(AssemblyName name)
        {
            string file = name.Name + ".dll";
            return name.Name switch
            {
                "Left" or "Right" => LoadFromAssemblyPath(Path.Combine(root, file)),
                "Api" or "Moved" or "Outside" or "Relay" =>
                    LoadFromAssemblyPath(Path.Combine(root, variant, file)),
                _ => null
            };
        }
    }

    private static string Arguments(Type[] arguments)
    {
        string code = "";
        foreach (Type type in arguments)
        {
            code += type == typeof(int) ? "I" : type == typeof(string) ? "S" :
                type == typeof(int[]) ? "[I]" : type == typeof(string[]) ? "[S]" :
                throw new InvalidDataException(type.FullName);
        }
        return code.Length == 0 ? "-" : code;
    }

    private static void CheckInheritance(Assembly caller, MetadataReader metadata)
    {
        var edges = caller.GetType("InheritedSites", true)!;
        MethodBase Resolve(string name, byte opcode = 0x28, bool open = false)
        {
            var method = edges.GetMethod(name)!;
            byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length != 7 || il[0] != 2 || il[1] != opcode || il[6] != 0x2a)
            {
                throw new InvalidDataException(name);
            }
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(2, 4));
            if (open)
            {
                var specification = (MethodSpecificationHandle)MetadataTokens.EntityHandle(token);
                token = MetadataTokens.GetToken(metadata.GetMethodSpecification(specification).Method);
            }
            return method.Module.ResolveMethod(token)!;
        }
        try
        {
            Resolve("Create", 0x73);
            throw new InvalidDataException("inherited constructor");
        }
        catch (MissingMethodException) { }
        var fixedType = Resolve("Fixed").DeclaringType!;
        var vectorType = Resolve("VectorCall").DeclaringType!;
        if (fixedType.Name != "ConstantBase`1" || Arguments(fixedType.GetGenericArguments()) != "I" ||
            vectorType.Name != "VectorBase`1" || Arguments(vectorType.GetGenericArguments()) != "[I]")
        {
            throw new InvalidDataException("projected base arguments");
        }
        var guard = (MethodInfo)Resolve("Guard", open: true);
        if (guard.DeclaringType!.Name != "MiddleService")
        {
            throw new InvalidDataException("wrong inherited constraint owner");
        }
        try
        {
            Resolve("Guard");
            throw new InvalidDataException("continued lookup after a constraint failure");
        }
        catch (System.Security.VerificationException) { }
    }

    private static void Record(TextWriter log, MetadataReader metadata, MethodInfo caller,
                               int offset, int token, bool forwarded)
    {
        EntityHandle handle = MetadataTokens.EntityHandle(token);
        if (handle.Kind == HandleKind.MethodSpecification)
        {
            handle = metadata.GetMethodSpecification((MethodSpecificationHandle)handle).Method;
        }
        if (handle.Kind != HandleKind.MemberReference)
        {
            throw new InvalidDataException(caller.Name);
        }
        int member = MetadataTokens.GetToken(handle);
        log.Write($"{caller.Name} {caller.MetadataToken} {offset} {token} {member} ");
        MethodInfo open;
        try
        {
            open = (MethodInfo)caller.Module.ResolveMethod(member)!;
        }
        catch (MissingMethodException)
        {
            log.WriteLine("missing");
            return;
        }
        string target = open.Module.Assembly.GetName().Name!;
        if (target != (forwarded ? "Moved" : "Api"))
        {
            throw new InvalidDataException(target);
        }
        var mvid = Convert.ToHexString(open.Module.ModuleVersionId.ToByteArray());
        log.Write($"{target} {mvid} {open.DeclaringType!.MetadataToken} {open.MetadataToken} ");
        if (forwarded)
        {
            // The explicit facade resolver chooses the open definition only.
            log.WriteLine("forwarded");
            return;
        }
        try
        {
            var closed = (MethodInfo)caller.Module.ResolveMethod(token)!;
            if (closed.MetadataToken != open.MetadataToken || closed.Module != open.Module)
            {
                throw new InvalidDataException(caller.Name);
            }
            var types = closed.DeclaringType!.GetGenericArguments();
            var methods = closed.GetGenericArguments();
            if (closed.IsGenericMethod)
            {
                closed.GetGenericMethodDefinition().MakeGenericMethod(methods);
            }
            log.WriteLine($"{Arguments(types)} {Arguments(methods)}");
        }
        catch (Exception e) when (e is ArgumentException or System.Security.VerificationException)
        {
            if (caller.Name != "Constrained")
            {
                throw;
            }
            log.WriteLine("constraint");
        }
    }

    private static void Inspect(string variant, string directory)
    {
        string root = AppContext.BaseDirectory;
        var context = new Fixtures(root, variant);
        string path = Path.Combine(root, "Caller.dll");
        using var pe = new PEReader(File.OpenRead(path));
        var metadata = pe.GetMetadataReader();
        var sites = context.LoadFromAssemblyPath(path).GetType("Sites", throwOnError: true)!;
        using var log = File.CreateText(Path.Combine(directory, variant + ".clr"));
        foreach (var site in sites.GetMethods(BindingFlags.Public | BindingFlags.Static |
                                              BindingFlags.DeclaredOnly))
        {
            byte[] il = site.GetMethodBody()!.GetILAsByteArray()!;
            int count = 0;
            for (int i = 0; i < il.Length; ++i)
            {
                switch (il[i])
                {
                    case 0x02: case 0x03: case 0x2a: case 0x4a: case 0x58:
                        break; // ldarg.0/1, ret, ldind.i4, add
                    case 0x28: case 0x6f:
                        int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i + 1, 4));
                        Record(log, metadata, site, i, token, variant == "forwarded");
                        i += 4;
                        ++count;
                        break;
                    default:
                        throw new InvalidDataException($"{site.Name} IL_{i:X4} 0x{il[i]:X2}");
                }
            }
            if (count != (site.Name == "Repeated" ? 2 : 1))
            {
                throw new InvalidDataException(site.Name);
            }
        }
        if (variant == "reordered") CheckInheritance(sites.Assembly, metadata);
        context.Unload();
        Console.WriteLine($".NET {Environment.Version} {variant} reflection");
    }

    // Produce two valid modules from scratch with deliberately identical
    // assembly identity and MVID. Only their overload order differs.
    private static void Synthetic(string variant, bool reverse, int levels = 0)
    {
        var id = new Guid("1373426c-11b7-412a-8b0e-f45e8ad2c3c8");
        var md = new MetadataBuilder();
        md.AddModule(0, md.GetOrAddString("Api.dll"), md.GetOrAddGuid(id), default, default);
        md.AddAssembly(md.GetOrAddString("Api"), new Version(0, 0, 0, 0), default, default, 0,
                       AssemblyHashAlgorithm.None);
        var runtime = Assembly.Load("System.Runtime").GetName();
        var scope = md.AddAssemblyReference(md.GetOrAddString(runtime.Name!), runtime.Version!,
                                            default, md.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
        var core = typeof(object).Assembly.GetName();
        md.AddAssemblyReference(md.GetOrAddString(core.Name!), core.Version!, default,
                                md.GetOrAddBlob(core.GetPublicKey()!), AssemblyFlags.PublicKey, default);
        var parent = md.AddTypeReference(scope, md.GetOrAddString("System"), md.GetOrAddString("Object"));
        var firstField = MetadataTokens.FieldDefinitionHandle(1);
        var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
        md.AddTypeDefinition(0, default, md.GetOrAddString("<Module>"), default, firstField, firstMethod);
        if (levels == 0)
        {
            const TypeAttributes kind = TypeAttributes.Abstract | TypeAttributes.Sealed;
            var outer = md.AddTypeDefinition(kind | TypeAttributes.Public, md.GetOrAddString("Wire"),
                                             md.GetOrAddString("Api"), parent, firstField, firstMethod);
            var inner = md.AddTypeDefinition(kind | TypeAttributes.NestedPublic, default,
                                             md.GetOrAddString("Methods"), parent, firstField, firstMethod);
            md.AddNestedType(inner, outer);
        }
        else
        {
            EntityHandle previous = parent;
            for (int i = 1; i <= levels; ++i)
            {
                var name = i == levels ? "Service" : $"Layer{i}";
                previous = md.AddTypeDefinition(TypeAttributes.Public, md.GetOrAddString("Wire"),
                    md.GetOrAddString(name), previous, firstField,
                    MetadataTokens.MethodDefinitionHandle(i == 1 ? 1 : 3));
            }
        }
        var bodies = new BlobBuilder();
        var encoder = new MethodBodyStreamEncoder(bodies);
        foreach (byte tag in reverse ? new byte[] { 9, 8 } : new byte[] { 8, 9 })
        {
            var il = new InstructionEncoder(new BlobBuilder());
            il.LoadConstantI4(1);
            il.OpCode(ILOpCode.Ret);
            var flags = levels == 0 ? MethodAttributes.Public | MethodAttributes.Static : MethodAttributes.Public;
            var signature = levels == 0 ? new byte[] { 0, 1, 8, tag } : new byte[] { 0x20, 1, 8, 8 };
            var name = levels == 0 ? "Select" : tag == 8 ? "Apply" : "Spare";
            md.AddMethodDefinition(flags, MethodImplAttributes.IL, md.GetOrAddString(name),
                md.GetOrAddBlob(signature), encoder.AddMethodBody(il, 1),
                MetadataTokens.ParameterHandle(1));
        }
        var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(),
            new MetadataRootBuilder(md), bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
        var bytes = new BlobBuilder();
        builder.Serialize(bytes);
        string root = AppContext.BaseDirectory;
        Directory.CreateDirectory(Path.Combine(root, variant));
        File.WriteAllBytes(Path.Combine(root, variant, "Api.dll"), bytes.ToArray());

        var context = new Fixtures(root, variant);
        var sites = context.LoadFromAssemblyPath(Path.Combine(root, "Caller.dll")).GetType("Sites", true)!;
        var caller = sites.GetMethod(levels == 0 ? "Signed" : "Instance")!;
        byte[] code = caller.GetMethodBody()!.GetILAsByteArray()!;
        int offset = levels == 0 ? 1 : 2;
        int token = BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(offset + 1, 4));
        var selected = caller.Module.ResolveMethod(token)!;
        int expected = reverse ? 0x06000002 : 0x06000001;
        if (code[offset] != (levels == 0 ? 0x28 : 0x6f) || selected.Module.ModuleVersionId != id ||
            selected.Name != (levels == 0 ? "Select" : "Apply") || selected.MetadataToken != expected ||
            (levels != 0 && selected.DeclaringType!.Name != "Layer1"))
        {
            throw new InvalidDataException(variant);
        }
        context.Unload();
        Console.WriteLine($"{variant} MVID {id} {selected.Name} {selected.MetadataToken:X8}");
    }

    // Two equal TypeDef numbers and even identical MemberRef signature bytes
    // denote different things in different modules. The derived Service has
    // Apply(uint) while its base has Apply(int), both at MethodDef row 1.
    private static void WriteNeighbor(string directory, bool parent)
    {
        string assembly = parent ? "Outside" : "Api";
        var id = new Guid(parent ? "af8ca170-f778-4dbd-a24d-95e2307e3211" : "af8ca170-f778-4dbd-a24d-95e2307e3212");
        var md = new MetadataBuilder();
        var version = new Version(0, 0, 0, 0);
        md.AddModule(0, md.GetOrAddString(assembly + ".dll"), md.GetOrAddGuid(id), default, default);
        md.AddAssembly(md.GetOrAddString(assembly), version, default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = Assembly.Load("System.Runtime").GetName();
        var system = md.AddAssemblyReference(md.GetOrAddString(runtime.Name!), runtime.Version!, default,
            md.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
        var neighbor = md.AddAssemblyReference(md.GetOrAddString(parent ? "Api" : "Outside"),
            version, default, default, 0, default);
        var names = md.AddAssemblyReference(md.GetOrAddString(parent ? "Left" : "Right"),
            version, default, default, 0, default);
        var root = md.AddTypeReference(system, md.GetOrAddString("System"), md.GetOrAddString("Object"));
        var frame = md.AddTypeReference(names, md.GetOrAddString("Coincident"), md.GetOrAddString("Frame"));
        var item = md.AddTypeReference(frame, default, md.GetOrAddString("Item"));
        var wire = md.GetOrAddString("Wire");
        var service = md.AddTypeReference(neighbor, wire, md.GetOrAddString("Service"));
        var api = md.AddTypeReference(neighbor, wire, md.GetOrAddString("Api"));
        var methods = md.AddTypeReference(api, default, md.GetOrAddString("Methods"));
        var first = MetadataTokens.FieldDefinitionHandle(1);
        var apply = MetadataTokens.MethodDefinitionHandle(1);
        var select = MetadataTokens.MethodDefinitionHandle(parent ? 3 : 2);
        md.AddTypeDefinition(0, default, md.GetOrAddString("<Module>"), default, first, apply);
        md.AddTypeDefinition(TypeAttributes.Public, wire, md.GetOrAddString("Service"),
                             parent ? root : service, first, apply);
        var outer = md.AddTypeDefinition(TypeAttributes.Public, wire, md.GetOrAddString("Api"), root, first, select);
        var inner = md.AddTypeDefinition(TypeAttributes.NestedPublic, default, md.GetOrAddString("Methods"),
                                         parent ? root : methods, first, select);
        md.AddNestedType(inner, outer);
        var bodies = new BlobBuilder();
        var encoder = new MethodBodyStreamEncoder(bodies);
        var parameters = MetadataTokens.ParameterHandle(1);
        var scalar = new InstructionEncoder(new BlobBuilder());
        scalar.LoadConstantI4(17);
        scalar.OpCode(ILOpCode.Ret);
        var body = encoder.AddMethodBody(scalar, 1);
        md.AddMethodDefinition(MethodAttributes.Public, MethodImplAttributes.IL, md.GetOrAddString("Apply"),
            md.GetOrAddBlob(new byte[] { 0x20, 1, 8, parent ? (byte)8 : (byte)9 }), body, parameters);
        if (parent)
        {
            var ctor = md.GetOrAddString(".ctor");
            var ctorRef = md.AddMemberReference(root, ctor, md.GetOrAddBlob(new byte[] { 0x20, 0, 1 }));
            var init = new InstructionEncoder(new BlobBuilder());
            init.LoadArgument(0);
            init.Call(ctorRef);
            init.OpCode(ILOpCode.Ret);
            var attributes = MethodAttributes.Public | MethodAttributes.SpecialName | MethodAttributes.RTSpecialName;
            md.AddMethodDefinition(attributes,
                MethodImplAttributes.IL, ctor, md.GetOrAddBlob(new byte[] { 0x20, 1, 1, 8 }),
                encoder.AddMethodBody(init, 1), parameters);
        }
        var itemSig = checked((byte)((MetadataTokens.GetRowNumber(item) << 2) | 1));
        md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
            md.GetOrAddString("Select"), md.GetOrAddBlob(new byte[] { 0, 1, 8, 0x12, itemSig }), body, parameters);
        var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
                                           bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
        var bytes = new BlobBuilder();
        builder.Serialize(bytes);
        File.WriteAllBytes(Path.Combine(directory, assembly + ".dll"), bytes.ToArray());
    }

    private static void CheckNeighbors()
    {
        var root = AppContext.BaseDirectory;
        var directory = Directory.CreateDirectory(Path.Combine(root, "neighbors")).FullName;
        WriteNeighbor(directory, false);
        WriteNeighbor(directory, true);
        var context = new Fixtures(root, "neighbors");
        var caller = context.LoadFromAssemblyPath(Path.Combine(root, "Caller.dll"));
        MethodBase Resolve(string owner, string name, int offset, byte opcode)
        {
            var wrapper = caller.GetType(owner, true)!.GetMethod(name)!;
            byte[] il = wrapper.GetMethodBody()!.GetILAsByteArray()!;
            if (il[offset] != opcode) throw new InvalidDataException(name);
            return wrapper.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1)))!;
        }
        void Check(string name, string module, int type, int method)
        {
            bool instance = name == "Instance";
            var result = Resolve("Sites", name, instance ? 2 : 1, instance ? (byte)0x6f : (byte)0x28);
            if (result.Module.Assembly.GetName().Name != module ||
                result.DeclaringType!.MetadataToken != (0x02000000 | type) ||
                result.MetadataToken != (0x06000000 | method))
            {
                throw new InvalidDataException(name);
            }
            Console.WriteLine($"neighbor {name} {module} TypeDef {type} MethodDef {method}");
        }
        Check("Instance", "Outside", 2, 1);
        Check("LeftItem", "Outside", 4, 3);
        Check("RightItem", "Api", 4, 2);
        try
        {
            Resolve("InheritedSites", "Create", 1, 0x73);
            throw new InvalidDataException("inherited cross-module constructor");
        }
        catch (MissingMethodException) { }
        context.Unload();
    }

    private static void CheckProjections()
    {
        var root = AppContext.BaseDirectory;
        var context = new Fixtures(root, "projections");
        var caller = context.LoadFromAssemblyPath(Path.Combine(root, "Caller.dll"));
        var cases = caller.GetType("Sites", true)!;
        var left = context.LoadFromAssemblyName(new AssemblyName("Left")).GetType("Coincident.Frame+Item", true)!;
        var right = context.LoadFromAssemblyName(new AssemblyName("Right")).GetType("Coincident.Frame+Item", true)!;
        var api = context.LoadFromAssemblyName(new AssemblyName("Api"));
        var holder = api.GetType("Wire.Holder`1", true)!.MakeGenericType(right);
        void Check(string name, int row, Type? value = null, Type? methodArgument = null)
        {
            var wrapper = cases.GetMethod(name)!;
            byte[] il = wrapper.GetMethodBody()!.GetILAsByteArray()!;
            int offset = name is "TypeFirst" or "MethodFirst" ? 2 : 1;
            if (il[offset] != 0x28) throw new InvalidDataException(name);
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
            MethodBase method;
            try { method = wrapper.Module.ResolveMethod(token)!; }
            catch (MissingMethodException) when (row == 0)
            {
                Console.WriteLine($"projected {name} {token:X8} missing");
                return;
            }
            var owner = method.DeclaringType!;
            Type[] args = owner.GetGenericArguments(), methodArgs = method.GetGenericArguments();
            Type third = value ?? left.MakeArrayType();
            Type fourth = (value ?? right).MakeArrayType();
            if (method.Module.Name != "Outside.dll" || method.MetadataToken != (0x06000000 | row) ||
                owner.MetadataToken != (value == null ? 0x02000003 : 0x02000002) ||
                args.Length != (value == null ? 5 : 4) || args[0] != left || args[1] != right ||
                args[2] != third || args[3] != fourth || (value == null && args[4] != holder) ||
                methodArgs.Length != (methodArgument == null ? 0 : 1) ||
                (methodArgument != null && methodArgs[0] != methodArgument))
            {
                throw new InvalidDataException(name);
            }
            Console.WriteLine($"projected {name} {token:X8} {method.Module.Name} {method.MetadataToken:X8}");
        }
        Check("ClosedInt", 1, typeof(int));
        Check("ClosedText", 1, typeof(string));
        Check("TypeFirst", 2, typeof(int), typeof(string));
        Check("MethodFirst", 3, typeof(int), typeof(string));
        Check("LeftItem", 5);
        Check("RightItem", 6);
        Check("GenericArray", 7, null, typeof(int));
        Check("LeftArray", 8);
        Check("RightArray", 9);
        Check("RightHolder", 10);
        Check("LeftHolder", 0);
        context.Unload();
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        File.WriteAllText(Path.Combine(args[0], "runtime.path"),
                          Path.GetDirectoryName(typeof(object).Assembly.Location)!);
        foreach (string variant in args.AsSpan(1))
        {
            Inspect(variant, args[0]);
        }
        Synthetic("first", false);
        Synthetic("second", true);
        Synthetic("hierarchy", false, 65);
        CheckNeighbors();
        CheckProjections();
    }
}
