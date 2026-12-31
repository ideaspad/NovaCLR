global using System;
global using System.Collections.Generic;
global using System.Linq;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Text.Json;
using System.Runtime.InteropServices;

// Independent reference metadata only. No method in the input files is called.
static class Catalog
{
    static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14" || !OperatingSystem.IsWindows() ||
            RuntimeInformation.ProcessArchitecture != Architecture.X64)
            throw new InvalidOperationException("Expected Windows x64 .NET 10.0.14");
        var codes = typeof(OpCodes).GetFields(BindingFlags.Static | BindingFlags.Public)
            .Where(field => field.FieldType == typeof(OpCode))
            .Select(field => (OpCode)field.GetValue(null)!)
            .Where(op => op.OpCodeType != OpCodeType.Nternal)
            .ToDictionary(op => op.Value & 0xffff, op => new[] { op.Name!, op.OperandType.ToString() });
        // Partition III.2.2 defines no. (FE 19 <unsigned int8>).
        // It is absent from the .NET 10 public Emit catalog.
        codes.Add(0xfe19, ["no.", "ShortInlineI"]);
        var inventory = new Inventory();
        using var bodies = new BinaryWriter(File.Create("framework.bin"));
        using var deps = JsonDocument.Parse(File.ReadAllBytes(Path.Combine(args[0], "Microsoft.NETCore.App.deps.json")));
        var managed = deps.RootElement.GetProperty("targets").GetProperty(".NETCoreApp,Version=v10.0/win-x64")
            .GetProperty("Microsoft.NETCore.App.Runtime.win-x64/10.0.14").GetProperty("runtime");
        foreach (var entry in managed.EnumerateObject().OrderBy(e => e.Name, StringComparer.Ordinal))
        {
            if (!entry.Name.EndsWith(".dll", StringComparison.Ordinal)) continue;
            using var stream = File.OpenRead(Path.Combine(args[0], entry.Name));
            using var pe = new PEReader(stream);
            var md = pe.GetMetadataReader();
            foreach (var handle in md.MethodDefinitions)
            {
                var m = md.GetMethodDefinition(handle);
                if (m.RelativeVirtualAddress == 0 ||
                    (m.ImplAttributes & MethodImplAttributes.CodeTypeMask) != MethodImplAttributes.IL) continue;
                var il = pe.GetMethodBody(m.RelativeVirtualAddress).GetILContent().AsSpan();
                inventory.Read(il);
                bodies.Write(il.Length);
                bodies.Write(il);
            }
        }
        var scan = inventory.OpCodes.ToDictionary(p => p.Key,
            p => new { encoding = p.Value.Encoding, count = p.Value.Count, methods = p.Value.Methods });
        Console.WriteLine(JsonSerializer.Serialize(new { codes, scan, bodies = inventory.Bodies }));
    }
}
