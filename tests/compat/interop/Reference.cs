using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static partial class Fixture
{
    private const string Module = "NovaFixture";

    [DllImport(Module, EntryPoint = "combine", ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    public static extern int Combine(int first, int second);

    [LibraryImport(Module, EntryPoint = "twice")]
    public static partial int Twice(int value);

    [DllImport(Module, EntryPoint = "constant", ExactSpelling = true)]
    public static extern int Constant();

    [DllImport(Module, EntryPoint = "missing", ExactSpelling = true)]
    public static extern int Unregistered(int value);

    [DllImport("OtherFixture", EntryPoint = "twice", ExactSpelling = true)]
    public static extern int Other(int value);

    [DllImport(Module, EntryPoint = "twice", ExactSpelling = true)]
    public static extern long WrongType(long value);

    [DllImport(Module, EntryPoint = "twice", ExactSpelling = true, SetLastError = true)]
    public static extern int LastError(int value);

    [DllImport(Module, EntryPoint = "twice", ExactSpelling = true, CallingConvention = CallingConvention.StdCall)]
    public static extern int StdCall(int value);

    [DllImport(Module, EntryPoint = "twice", ExactSpelling = true)]
    public static extern int Marshalled([MarshalAs(UnmanagedType.U4)] int value);

    [LibraryImport(Module, EntryPoint = "twice")]
    [UnmanagedCallConv(CallConvs = new[] { typeof(CallConvStdcall) })]
    public static partial int Modified(int value);

    [DllImport(Module, EntryPoint = "nested", ExactSpelling = true)]
    public static extern int Nested(int value);

    [DllImport(Module, EntryPoint = "throwing", ExactSpelling = true)]
    public static extern int Throwing(int value);

    [DllImport("../NovaFixture", EntryPoint = "twice", ExactSpelling = true)]
    public static extern int Path(int value);

    [DllImport(Module, EntryPoint = "twice")]
    public static extern int Inexact(int value);

    [DllImport(Module, EntryPoint = "twice", ExactSpelling = true)]
    public static extern int Alias(int value);

    public static int Ordinary(int value) => value;
}

internal static class Reference
{
    public static void Main()
    {
        using var stream = File.OpenRead(typeof(Fixture).Assembly.Location);
        using var pe = new PEReader(stream);
        MetadataReader reader = pe.GetMetadataReader();
        foreach (var handle in reader.MethodDefinitions)
        {
            var definition = reader.GetMethodDefinition(handle);
            if ((definition.Attributes & MethodAttributes.PinvokeImpl) == 0)
                continue;
            var import = definition.GetImport();
            string module = reader.GetString(reader.GetModuleReference(import.Module).Name);
            string entry = reader.GetString(import.Name);
            string name = reader.GetString(definition.Name);
            string signature = Convert.ToHexString(reader.GetBlobBytes(definition.Signature));
            Console.WriteLine($"{MetadataTokens.GetToken(handle):X8} {name} {module} {entry} " +
                              $"{(int)import.Attributes:X4} {signature}");
        }
        // Independent managed arithmetic reference, no native code invoked.
        foreach (int x in new int[] { -13, 0, 7, int.MinValue, int.MaxValue })
            Console.WriteLine($"values {x} {unchecked(x * 3 - 7)} {unchecked(x * 2)} {19}");
    }
}
