using System;
using System.IO;
using System.Linq;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

if (Environment.Version != new Version(10, 0, 10))
    throw new InvalidOperationException(Environment.Version.ToString());
if (typeof(TypeInitializationException).BaseType != typeof(SystemException) ||
    typeof(System.Runtime.AmbiguousImplementationException).BaseType != typeof(Exception) ||
    typeof(EntryPointNotFoundException).BaseType != typeof(TypeLoadException) ||
    typeof(TypeLoadException).BaseType != typeof(SystemException) ||
    typeof(ArgumentOutOfRangeException).BaseType != typeof(ArgumentException) ||
    typeof(ArgumentException).BaseType != typeof(SystemException) ||
    !typeof(IndexOutOfRangeException).IsSealed || !typeof(TypeInitializationException).IsSealed ||
    !typeof(System.Runtime.AmbiguousImplementationException).IsSealed)
    throw new InvalidOperationException("Unexpected exception hierarchy");

string path = typeof(Cases).Assembly.Location;
var bytes = File.ReadAllBytes(path);
using (var pe = new PEReader(File.OpenRead(path)))
using (var layout = File.CreateText("layout.txt"))
{
    var md = pe.GetMetadataReader();
    foreach (var name in new[] { "Nested", "Large", "Ordered", "Cleanup", "FilterOrder", "Sections", "CustomOrder" })
    {
        var method = typeof(Cases).GetMethod(name);
        var handle = (MethodDefinitionHandle)MetadataTokens.Handle(method.MetadataToken);
        int rva = md.GetMethodDefinition(handle).RelativeVirtualAddress;
        var section = pe.PEHeaders.SectionHeaders.Single(s =>
            rva >= s.VirtualAddress && rva - s.VirtualAddress < s.SizeOfRawData);
        int start = section.PointerToRawData + rva - section.VirtualAddress;
        var body = pe.GetMethodBody(rva);
        int il = start + (bytes[start + 1] >> 4) * 4;
        int table = (il + body.GetILBytes().Length + 3) & ~3;
        if (name == "CustomOrder")
        {
            if (bytes[table] != 1 || body.ExceptionRegions.Length != 4 ||
                MetadataTokens.GetToken(body.ExceptionRegions[0].CatchType) != typeof(LocalFailures.Leaf).MetadataToken)
                throw new InvalidOperationException("Expected local catch TypeDef");
            File.WriteAllText("local.txt", $"{table} {typeof(Cases).MetadataToken}");
            continue;
        }
        if (name == "Sections")
        {
            Split(bytes, table, body);
            File.WriteAllText("sections.txt", table.ToString());
            continue;
        }
        layout.WriteLine($"{name} {start} {body.GetILBytes().Length} {body.ExceptionRegions.Length}");
        if (name == "Cleanup")
        {
            if (body.ExceptionRegions[0].Kind != ExceptionRegionKind.Finally ||
                bytes[table] != 1 || bytes[table + 4] != 2)
                throw new InvalidOperationException("Expected small finally clause");
            bytes[table + 4] = 4;
        }
    }
}
File.WriteAllBytes("fault.dll", bytes);

Console.WriteLine(Language14.SpanEmpty());
Console.WriteLine(Cases.Distinct(0));
foreach (int arg in new[] { 0, int.MaxValue, 4 })
{
    Console.WriteLine(Cases.Nested(arg));
    Console.WriteLine(Cases.Ordered(arg));
    Console.WriteLine(Cases.CatchAll(arg));
    Console.WriteLine(Cases.Null(arg));
    Console.WriteLine(Cases.InHandler(arg));
    Console.WriteLine(Cases.Large(arg));
    Console.WriteLine(Cases.Cleanup(arg));
    Console.WriteLine(Cases.Rethrow(arg));
    Console.WriteLine(Cases.CleanupReplace(arg));
    Console.WriteLine(Cases.CrossCleanup(arg));
    Console.WriteLine(Cases.NestedInCleanup(arg));
    Console.WriteLine(Cases.RethrowAfterCatch(arg));
    Console.WriteLine(Cases.FilterOrder(arg));
    Console.WriteLine(Cases.FilterThrows(arg));
    Console.WriteLine(Cases.FilterLocal(arg));
    Console.WriteLine(Cases.FilterCross(arg));
    Console.WriteLine(Cases.ThrowExisting(arg));
    Console.WriteLine(Cases.ThrowNew(arg));
    Console.WriteLine(Cases.FilterRecovery(arg));
    Console.WriteLine(Cases.FilterCleanupOrder(arg));
    Console.WriteLine(Cases.FilterWritesLocal(arg));
    Console.WriteLine(Cases.CustomOrder(arg));
    Console.WriteLine(Cases.CustomIdentity(arg));
    Console.WriteLine(Cases.CustomFilter(arg));
    Console.WriteLine(Cases.CustomFramework(arg));
}
try { Console.WriteLine(Cases.CustomEscape(0)); }
catch (LocalFailures.Leaf ex) { Console.WriteLine(ex.GetType().FullName); }
try { Console.WriteLine(Cases.EscapeRethrow(0)); }
catch (DivideByZeroException ex) { Console.WriteLine(ex.GetType().FullName); }
try { Console.WriteLine(Cases.EscapeNull(0)); }
catch (NullReferenceException ex) { Console.WriteLine(ex.GetType().FullName); }
try { Console.WriteLine(Cases.Mismatch(0)); }
catch (DivideByZeroException ex) { Console.WriteLine(ex.GetType().FullName); }
Console.WriteLine(Cases.Mismatch(4));
int[] sectionInputs = { 0, int.MaxValue, 4, 27 };
foreach (int arg in sectionInputs) Console.WriteLine(Cases.Sections(arg));

var isolated = new AssemblyLoadContext("fault", isCollectible: true);
var faultAssembly = isolated.LoadFromAssemblyPath(Path.GetFullPath("fault.dll"));
var cleanup = faultAssembly.GetType("Cases").GetMethod("Cleanup");
foreach (int arg in new[] { 0, int.MaxValue, 4 })
    Console.WriteLine(cleanup.Invoke(null, new object[] { arg }));
var split = faultAssembly.GetType("Cases").GetMethod("Sections");
if (split.GetMethodBody().ExceptionHandlingClauses.Count != 2)
    throw new InvalidOperationException("review first-section compatibility");
foreach (int arg in sectionInputs)
{
    try { Console.WriteLine(split.Invoke(null, new object[] { arg })); }
    catch (System.Reflection.TargetInvocationException ex)
        when (ex.InnerException is OverflowException or NullReferenceException)
    {
        Console.WriteLine(ex.InnerException.GetType().FullName);
    }
}
isolated.Unload();

static void Split(byte[] image, int table, MethodBodyBlock body)
{
    if (image[table] != 0x41 || body.ExceptionRegions.Length != 21)
        throw new InvalidOperationException("expected 21 fat clauses");
    using var stream = new MemoryStream(image, table, 4 + 21 * 24, true);
    using var writer = new BinaryWriter(stream);
    foreach (var (first, count, fat) in new[] { (0, 2, false), (2, 1, true), (3, 18, false) })
    {
        int size = 4 + count * (fat ? 24 : 12);
        int flags = (fat ? 0x41 : 1) | (first + count < 21 ? 0x80 : 0);
        writer.Write((size << 8) | flags);
        for (int i = first; i < first + count; ++i)
        {
            var r = body.ExceptionRegions[i];
            if (fat)
            {
                writer.Write((int)r.Kind);
                writer.Write(r.TryOffset);
                writer.Write(r.TryLength);
                writer.Write(r.HandlerOffset);
                writer.Write(r.HandlerLength);
            }
            else
            {
                writer.Write(checked((ushort)r.Kind));
                writer.Write(checked((ushort)r.TryOffset));
                writer.Write(checked((byte)r.TryLength));
                writer.Write(checked((ushort)r.HandlerOffset));
                writer.Write(checked((byte)r.HandlerLength));
            }
            writer.Write(r.Kind == ExceptionRegionKind.Filter ? r.FilterOffset : MetadataTokens.GetToken(r.CatchType));
        }
    }
}
