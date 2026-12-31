using System;
using System.IO;
using System.Linq.Expressions;
using System.Numerics;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Threading;

// Independent .NET 10 observations only. This program never links or calls NovaCLR.
internal static class Observations
{
    private const string Key = "System.Runtime.CompilerServices.RuntimeFeature.IsDynamicCodeSupported";
    private static string events = "";

    private static void Check(bool ok, string reason)
    {
        if (!ok) throw new InvalidOperationException(reason);
    }

    private static void Inspect(string path, string fullName, string methodName, string signature)
    {
        using var file = File.OpenRead(path);
        using var pe = new PEReader(file);
        MetadataReader md = pe.GetMetadataReader();
        int count = 0;
        bool moduleInit = false;
        foreach (TypeDefinitionHandle id in md.TypeDefinitions)
        {
            TypeDefinition owner = md.GetTypeDefinition(id);
            if (!md.StringComparer.Equals(owner.Name, "<Module>")) continue;
            foreach (MethodDefinitionHandle member in owner.GetMethods())
                moduleInit |= md.StringComparer.Equals(md.GetMethodDefinition(member).Name, ".cctor");
        }
        foreach (TypeDefinitionHandle typeHandle in md.TypeDefinitions)
        {
            TypeDefinition type = md.GetTypeDefinition(typeHandle);
            string ns = md.GetString(type.Namespace);
            string name = (ns.Length == 0 ? "" : ns + ".") + md.GetString(type.Name);
            if (name != fullName) continue;
            bool typeInit = false;
            foreach (MethodDefinitionHandle member in type.GetMethods())
                typeInit |= md.StringComparer.Equals(md.GetMethodDefinition(member).Name, ".cctor");
            Check(!moduleInit && !typeInit, "unexpected initialization obligation");
            foreach (MethodDefinitionHandle handle in type.GetMethods())
            {
                MethodDefinition method = md.GetMethodDefinition(handle);
                if (!md.StringComparer.Equals(method.Name, methodName)) continue;
                string blob = Convert.ToHexString(md.GetBlobBytes(method.Signature));
                if (blob != signature) continue;
                Check((method.Attributes & MethodAttributes.Static) != 0, "non-static");
                int rva = method.RelativeVirtualAddress;
                Check(pe.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(rva, 1), out int body),
                      "body outside section");
                MethodBodyBlock block = pe.GetMethodBody(rva);
                int row = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.MethodDef)
                        + (MetadataTokens.GetRowNumber(handle) - 1) * md.GetTableRowSize(TableIndex.MethodDef);
                int rowBytes = md.GetTableRowSize(TableIndex.MethodDef);
                Console.WriteLine($"method {Path.GetFileName(path)} {name}.{methodName} sig={blob} " +
                    $"token={MetadataTokens.GetToken(handle):X8} row={row:X}/{rowBytes} rva={rva:X} body={body:X} " +
                    $"size={block.Size} maxStack={block.MaxStack} IL={Convert.ToHexString(block.GetILBytes()!)}");
                ++count;
            }
        }
        Check(count == 1, "missing or ambiguous definition");
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Mixed
    {
        public byte A;
        public object B;
        public byte C;
    }

    private static void LayoutAndMemory()
    {
        var mixed = new Mixed { A = 1, B = new object(), C = 2 };
        ref byte start = ref Unsafe.As<Mixed, byte>(ref mixed);
        nint a = Unsafe.ByteOffset(ref start, ref mixed.A);
        nint b = Unsafe.ByteOffset(ref start, ref Unsafe.As<object, byte>(ref mixed.B));
        nint c = Unsafe.ByteOffset(ref start, ref mixed.C);
        int stride = Unsafe.SizeOf<Mixed>();
        var adjacent = new Mixed[2];
        nint delta = Unsafe.ByteOffset(ref adjacent[0], ref adjacent[1]);
        bool references = RuntimeHelpers.IsReferenceOrContainsReferences<Mixed>();
        Console.WriteLine($"layout size={stride} stride={delta} a={a} b={b} c={c} refs={references}");
        Check(stride == 16 && delta == 16 && a == 8 && b == 0 && c == 9 && references, "managed layout");
        Check(typeof(int).GetField("m_value", BindingFlags.NonPublic | BindingFlags.Instance)?.FieldType == typeof(int)
              && Unsafe.SizeOf<int>() == 4 && typeof(IBinaryInteger<int>).IsAssignableFrom(typeof(int)),
              "Int32 shape");

        Mixed[] values = [mixed, mixed, mixed, mixed];
        values.AsSpan(1, 2).Clear();
        Check(values[1].B == null && values[2].B == null && values[1].A == 0 && values[2].C == 0 &&
              ReferenceEquals(values[0].B, mixed.B) && ReferenceEquals(values[3].B, mixed.B), "clear");
        int length = MemoryMarshal.Cast<byte, ushort>(new byte[3].AsSpan()).Length;
        Check(length == 1, "cast");
        int[] items = [1, 2, 3, 4];
        items.AsSpan(0, 3).CopyTo(items.AsSpan(1));
        Check(items.AsSpan().SequenceEqual([1, 1, 2, 3]), "overlap right");
        items.AsSpan(1).CopyTo(items.AsSpan(0, 3));
        Check(items.AsSpan().SequenceEqual([1, 2, 3, 3]), "overlap left");
        float zero = 0f;
        Interlocked.CompareExchange(ref zero, 7f, -0.0f);
        float nan = BitConverter.Int32BitsToSingle(0x7fc00037);
        float location = nan;
        Interlocked.CompareExchange(ref location, 7f, nan);
        Check(BitConverter.SingleToInt32Bits(zero) == 0 && location == 7f, "CAS");
        Console.WriteLine("memory Int32=4 self=true recursive=true cast=1 clear=ok overlap=ok zero=miss nan=hit");
    }

    private static int Depth<T>(int n) => n == 0 ? 1 : 1 + Depth<System.Collections.Generic.List<T>>(n - 1);

    private sealed class First : Exception {}
    private sealed class Second : Exception {}
    private sealed class Marker(int value) { public int Value = value; }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Filter(ref Marker x, bool catchInside)
    {
        events += "F";
        try
        {
            x = new Marker(9);
            throw new Second();
        }
        catch (Second) when (catchInside)
        {
            events += "C";
            return true;
        }
        finally
        {
            GC.Collect();
            events += "f";
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Lower(ref Marker x, int length)
    {
        Span<int> block = stackalloc int[length];
        block[^1] = 37;
        try
        {
            events += "B";
            throw new First();
        }
        finally
        {
            GC.Collect();
            events += $"b{x.Value}/{block[^1]}";
        }
    }

    private static void Unwind(bool catchInside)
    {
        events = "";
        var x = new Marker(1);
        var y = new Marker(8);
        try { Lower(ref x, 12); }
        catch (First) when (Filter(ref x, catchInside)) { events += "A"; }
        catch (First) { events += $"Y{y.Value}"; }
        Console.WriteLine($"unwind caught={catchInside} events={events}");
        Check(events == (catchInside ? "BFCfb9/37A" : "BFfb9/37Y8"), "exception search");
    }

    private static class Failing
    {
        internal static readonly int Value;
        static Failing()
        {
            try
            {
                events += "1";
                Value = 5;
                throw new First();
            }
            finally { events += "2"; }
        }
    }

    private static bool SawFailure(TypeInitializationException e)
    {
        GC.Collect();
        events += e.InnerException is First ? "W" : "?";
        return true;
    }

    private static void Initialization()
    {
        events = "";
        for (int i = 0; i < 2; ++i)
        {
            try { _ = Failing.Value; }
            catch (TypeInitializationException ex) when (SawFailure(ex)) { events += "H"; }
        }
        Console.WriteLine($"init events={events}");
        Check(events == "12WHWH", "initialization failure");
    }

    // Separate JIT entry so the configuration write can precede the first
    // explicit initialization request. Earlier runtime reads remain possible.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Probes(string mode)
    {
        RuntimeHelpers.RunClassConstructor(typeof(RuntimeFeature).TypeHandle);
        if (mode == "late") AppContext.SetSwitch(Key, true);
        bool found = AppContext.TryGetSwitch(Key, out bool config);
        bool supported = RuntimeFeature.IsDynamicCodeSupported;
        bool compiled = RuntimeFeature.IsDynamicCodeCompiled;
        Console.WriteLine($"probe {mode} switch={found}/{config} dynamic={supported}/{compiled}");
        bool expected = mode is "default" or "object" or "early";
        Check(found == (mode is "string" or "early" or "late") && config == (mode is "early" or "late") &&
              supported == expected && compiled == expected, "configuration or initialization order");
        Check(RuntimeFeature.IsSupported("ByRefFields") && RuntimeFeature.IsSupported("VirtualStaticsInInterfaces") &&
              !RuntimeFeature.IsSupported("NoSuchRuntimeFeature"), "known and unknown probes");
        ParameterExpression x = Expression.Parameter(typeof(int));
        BinaryExpression body = Expression.Add(x, Expression.Constant(1));
        for (int pass = 0; pass < 2; ++pass)
        {
            var generic = Expression.Lambda<Func<int, int>>(body, x);
            LambdaExpression typed = Expression.Lambda(typeof(Func<int, int>), body, x);
            Delegate[] calls = [generic.Compile(), generic.Compile(true), typed.Compile(), typed.Compile(true)];
            string shape = "";
            foreach (Delegate call in calls)
            {
                Check(((Func<int, int>)call)(41) == 42, "lambda");
                shape += call.Method is DynamicMethod ? "D" : "O";
            }
            Console.WriteLine($"lambda {mode} pass={pass} shape={shape} values=42,42,42,42");
            Check(shape == (expected ? "DODO" : "OOOO"), "delegate shape on the pinned runtime");
        }
    }

    public static void Main(string[] args)
    {
        if (args[0] == "inspect")
        {
            Check(Environment.Version == new Version(10, 0, 14) && IntPtr.Size == 8 &&
                  OperatingSystem.IsWindows() && RuntimeInformation.ProcessArchitecture == Architecture.X64,
                  "expected .NET 10.0.14 Windows x64");
            Inspect(args[1], "Nova.Tests.KernelCases", "Clamp", "00010808");
            Inspect(args[1], "Nova.Tests.KernelCases", "Wrap", "00010808");
            Inspect(args[2], "Probe", "Clamp", "0002080808");
            Check(Depth<int>(0) == 1 && Depth<int>(2) == 3, "finite generic depth");
            Console.WriteLine("depth 1,3");
            LayoutAndMemory();
            Unwind(false);
            Unwind(true);
            Initialization();
            return;
        }
        switch (args[0])
        {
            case "default": break;
            case "object": AppContext.SetData(Key, false); break;
            case "string": AppContext.SetData(Key, "false"); break;
            case "early": AppContext.SetData(Key, "false"); AppContext.SetSwitch(Key, true); break;
            case "late": AppContext.SetData(Key, "false"); break;
            default: throw new ArgumentException("unknown probe");
        }
        Probes(args[0]);
    }
}
