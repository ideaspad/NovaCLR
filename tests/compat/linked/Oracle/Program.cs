using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using Linked;

internal static class Program
{
    private static readonly int[] Inputs =
    {
        int.MinValue, -715827883, -715827882, -8, -1, 0, 1, 4, 42,
        715827882, 715827883, int.MaxValue, 7
    };

    private static int Dependency(Type caller, Type target)
    {
        using var stream = File.OpenRead(caller.Assembly.Location);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        int rid = 0;
        foreach (var handle in reader.AssemblyReferences)
        {
            ++rid;
            var reference = reader.GetAssemblyReference(handle);
            if (reference.GetAssemblyName().FullName == target.Assembly.FullName)
                return rid;
        }
        throw new InvalidDataException("Missing exact assembly identity");
    }

    // Match opcodes at boundaries and resolve each call in its own module.
    // These checks justify the native instruction/depth limits below.
    private static void CheckBody(Type type, string name, Type target, string callee,
                                  params byte[] expected)
    {
        var method = type.GetMethod(name);
        var bytes = method.GetMethodBody().GetILAsByteArray();
        int pc = 0;
        foreach (var opcode in expected)
        {
            if (bytes[pc++] != opcode)
                throw new InvalidDataException($"{type}.{name} IL={Convert.ToHexString(bytes)}");
            if (opcode == 0x28)
            {
                int token = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(pc));
                var resolved = method.Module.ResolveMethod(token);
                if ((token >> 24) != 0x0a || resolved.DeclaringType != target || resolved.Name != callee)
                    throw new InvalidDataException($"Unexpected call in {type}.{name}");
                pc += 4;
            }
        }
        if (pc != bytes.Length)
            throw new InvalidDataException("Unexpected trailing instruction");
    }

    private static void Record(string module, string method, int x, int y, Func<int> invoke)
    {
        string outcome;
        try
        {
            outcome = $"ok {invoke()}";
        }
        catch (OverflowException)
        {
            outcome = "overflow 0";
        }
        catch (ArgumentOutOfRangeException)
        {
            outcome = "range 0";
        }
        catch (MissingMethodException)
        {
            outcome = "missing 0";
        }
        Console.WriteLine($"{module} {method} {x} {y} {outcome}");
    }

    private static void Original()
    {
        CheckBody(typeof(Root), "Evaluate", typeof(Middle), "Evaluate", 2, 0x28, 0x19, 0x59, 0x2a);
        CheckBody(typeof(Middle), "Evaluate", typeof(Leaf), "Evaluate", 2, 0x28, 0x1d, 0x58, 0x2a);
        CheckBody(typeof(Leaf), "Evaluate", null, null, 2, 0x19, 0xd8, 0x2a);
        CheckBody(typeof(Root), "Combine", typeof(Middle), "Evaluate", 2, 0x28, 3, 0x28, 0x58, 0x2a);
        CheckBody(typeof(Root), "Builtin", typeof(Middle), "Builtin", 2, 0x28, 0x2a);
        CheckBody(typeof(Middle), "Builtin", typeof(Leaf), "Builtin", 2, 0x28, 0x2a);
        CheckBody(typeof(Leaf), "Builtin", typeof(int), "PopCount", 0x16, 2, 0xda, 0x28, 0x2a);
        foreach (int x in Inputs)
        {
            Record("Root", "Evaluate", x, 0, () => Root.Evaluate(x));
            Record("Middle", "Evaluate", x, 0, () => Middle.Evaluate(x));
            Record("Leaf", "Evaluate", x, 0, () => Leaf.Evaluate(x));
            Record("Root", "Builtin", x, 0, () => Root.Builtin(x));
            foreach (int y in Inputs)
                Record("Root", "Combine", x, y, () => Root.Combine(x, y));
        }
    }

    private static void PlatformCalls()
    {
        foreach (var name in new[] { "Abs", "Log2" })
        {
            CheckBody(typeof(RootBoundary), name, typeof(MiddleBoundary), name, 2, 0x28, 0x2a);
            CheckBody(typeof(MiddleBoundary), name, typeof(LeafBoundary), name, 2, 0x28, 0x2a);
            CheckBody(typeof(LeafBoundary), name, typeof(int), name, 2, 0x28, 0x2a);
            Console.WriteLine(typeof(LeafBoundary).GetMethod(name).MetadataToken);
        }
        foreach (int x in Inputs)
        {
            Record("RootBoundary", "Abs", x, 0, () => RootBoundary.Abs(x));
            Record("RootBoundary", "Log2", x, 0, () => RootBoundary.Log2(x));
        }
    }

    private static void Initialization()
    {
        foreach (var type in new[] { typeof(RootInit), typeof(MiddleInit), typeof(LeafInit) })
        {
            var field = type.GetField("Value", BindingFlags.Static | BindingFlags.NonPublic);
            if (type.TypeInitializer.MetadataToken != 0x06000004 ||
                type.GetMethod("Read").MetadataToken != 0x06000005 ||
                field.MetadataToken != 0x04000001 || !field.IsInitOnly)
                throw new InvalidDataException("expected overlapping initializer and field tokens");
            Console.WriteLine($"init {type.Name} {Convert.ToHexString(type.TypeInitializer.GetMethodBody().GetILAsByteArray())}");
        }
        var add = typeof(LeafInit).GetMethod("Read").GetMethodBody().GetILAsByteArray();
        if (add[6] != 0xd6 || typeof(MiddleFailure).TypeInitializer.MetadataToken != 0x06000006 ||
            typeof(RootFailure).TypeInitializer.MetadataToken != 0x06000006)
            throw new InvalidDataException("unexpected initializer failure sites");
        Console.WriteLine($"ok {RootGate.Choose(0)} {RootInit.Read(0)} {RootInit.Read(99)} {MiddleInit.Read(10)} {LeafInit.Read(1)}");
        Exception first = null;
        foreach (Func<int> invoke in new Func<int>[] { () => RootGate.Choose(1), () => RootGate.Choose(1),
                                                       () => MiddleFailure.Read(1), () => RootFailure.Read(1) })
        {
            try
            {
                invoke();
                throw new InvalidDataException("initializer succeeded");
            }
            catch (TypeInitializationException error)
            {
                Exception cause = error.InnerException;
                while (cause is TypeInitializationException nested)
                    cause = nested.InnerException;
                if (cause is not OverflowException)
                    throw;
                Console.WriteLine($"failed {error.TypeName} {cause.GetType().Name} {ReferenceEquals(first, cause)}");
                first ??= cause;
            }
        }
        Console.WriteLine($"recovery {RootGate.Choose(0)} {RootInit.Read(1)}");
    }

    private static void ModuleCalls()
    {
        Console.WriteLine($"skip {ModuleCaller.Choose(0)}");
        Exception first = null;
        foreach (Func<int> invoke in new Func<int>[] { () => ModuleCaller.Choose(3),
                                                       () => ModuleCaller.Other(5), () => ModuleCaller.Choose(7) })
        {
            try
            {
                Console.WriteLine($"module {invoke()}");
            }
            catch (TypeInitializationException error)
            {
                var cause = error.InnerException;
                if (cause is not OverflowException)
                    throw;
                Console.WriteLine($"failed {error.TypeName} {cause.GetType().Name} {ReferenceEquals(first, cause)}");
                first ??= cause;
            }
        }
        Console.WriteLine($"after {ModuleCaller.Choose(0)} {LeafInit.Read(1)}");
    }

    private static void FieldCalls()
    {
        foreach (var type in new[] { typeof(Deferred), typeof(DeferredFailure) })
            if ((type.Attributes & TypeAttributes.BeforeFieldInit) == 0)
                throw new InvalidDataException("missing BeforeFieldInit");
        Console.WriteLine($"recursive {Recursive.Read(2)} {RecursiveA.Read(3)} {RecursiveB.Read(7)}");
        Console.WriteLine($"deferred {Deferred.Choose(0)} {Deferred.Choose(2)} {Deferred.Choose(5)}");
        Console.WriteLine($"skip {DeferredFailure.Choose(0)}");
        Exception first = null;
        for (int i = 0; i < 2; ++i)
        {
            try
            {
                DeferredFailure.Choose(1);
                throw new InvalidDataException("expected deferred failure");
            }
            catch (TypeInitializationException error)
            {
                var cause = error.InnerException;
                if (cause is not OverflowException)
                    throw;
                Console.WriteLine($"failed {error.TypeName} {cause.GetType().Name} {ReferenceEquals(first, cause)}");
                first ??= cause;
            }
        }
        Console.WriteLine($"after {DeferredFailure.Choose(0)}");
    }

    private static void GenericCalls(bool multiple)
    {
        if (multiple)
        {
            var rotate = typeof(LeafGeneric).GetMethod("Rotate");
            var body = rotate.GetMethodBody();
            var second = rotate.GetGenericArguments()[1];
            bool hasSecond = false;
            foreach (var local in body.LocalVariables)
                hasSecond |= local.LocalType == second;
            if (!hasSecond || !body.InitLocals)
                throw new InvalidDataException("Expected a zero-initialized !!1 local");
        }
        foreach (int x in Inputs)
        {
            int y = unchecked(7 - x);
            void Run(string name, int second, Func<int> invoke)
            {
                try { Console.WriteLine($"{name} {x} {second} ok {invoke()}"); }
                catch (OverflowException) { Console.WriteLine($"{name} {x} {second} overflow 0"); }
                catch (MissingMethodException) { Console.WriteLine($"{name} {x} {second} missing 0"); }
                catch (System.Security.VerificationException) { Console.WriteLine($"{name} {x} {second} constraint 0"); }
            }
            if (multiple)
            {
                Run("Rotate", y, () => GenericCaller.Rotate(x, y));
                Run("Last", y, () => GenericCaller.Last(x, y));
                Run("Pair", y, () => GenericCaller.Pair(x, y));
                Run("First", y, () => GenericCaller.First(x, y));
                Run("PairCached", y, () => GenericCaller.PairCached(x, y));
                Run("Three", 0, () => GenericCaller.Three(x));
                Run("LocalSwap", y, () => GenericCaller.LocalSwap(x, y));
                Run("SeedSum", y, () => GenericCaller.SeedSum(x, y));
                Run("Recurse", y, () => GenericCaller.Recurse(x, y));
                continue;
            }
            Run("Echo", 0, () => GenericCaller.Echo(x));
            Run("Constrained", 0, () => GenericCaller.Constrained(x));
            Run("Pick", y, () => GenericCaller.Pick(x, y));
            Run("Sum", x, () => GenericCaller.Sum(x, x));
            Run("Repeated", y, () => GenericCaller.Repeated(x, y));
        }
        if (!multiple)
            Console.WriteLine($"initialized {GenericCaller.Initialized(36)} {GenericCaller.Initialized(-6)}");
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (args.Length == 1 && args[0] == "platform")
        {
            PlatformCalls();
            return;
        }
        if (args.Length == 1 && args[0] is "generic" or "multiple")
        {
            GenericCalls(args[0] == "multiple");
            return;
        }
        if (args.Length == 1 && args[0] == "modules")
        {
            ModuleCalls();
            return;
        }
        if (args.Length == 1 && args[0] == "fields")
        {
            FieldCalls();
            return;
        }
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"{Dependency(typeof(Root), typeof(Middle))} {Dependency(typeof(Middle), typeof(Leaf))}");
        foreach (var type in new[] { typeof(Root), typeof(Middle), typeof(Leaf) })
        {
            if (type.GetMethod("Evaluate").MetadataToken != 0x06000001 ||
                type.GetMethod("Builtin").MetadataToken != 0x06000002)
                throw new InvalidDataException("Expected coincident MethodDef tokens");
            Console.WriteLine(Convert.ToHexString(type.Module.ModuleVersionId.ToByteArray()));
        }
        if (args.Length == 0)
        {
            Original();
            return;
        }
        if (args[0] == "initialization")
        {
            Initialization();
            return;
        }
        Record("Root", "Evaluate", 4, 0, () => Root.Evaluate(4));
        Record("Root", "Builtin", -4, 0, () => Root.Builtin(-4));
    }
}
