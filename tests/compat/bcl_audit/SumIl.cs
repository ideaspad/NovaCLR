// Static IL and signature inventory for Enumerable.Sum(IEnumerable<int>).
// Run through sum_il.py. Resolve calls in their caller's generic context.
// No branch here invokes Sum or indicates that any path ran in NovaCLR.
// Routes.csproj glob includes this file. Only the standalone probe defines SUM_IL.
#if SUM_IL
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;

static class SumIl
{
    static readonly Module Linq = typeof(Enumerable).Module;
    static readonly Dictionary<ushort, OpCode> Codes = typeof(OpCodes).GetFields()
        .Where(f => f.FieldType == typeof(OpCode)).Select(f => (OpCode)f.GetValue(null))
        .ToDictionary(op => unchecked((ushort)op.Value));
    static readonly Queue<MethodBase> Pending = new();
    static readonly HashSet<MethodBase> Seen = new();

    static Type[] Args(MethodBase m) => m.IsGenericMethod ? m.GetGenericArguments() : Type.EmptyTypes;
    static string Hex(byte[] value) => Convert.ToHexString(value);
    static string Token(EntityHandle h) => MetadataTokens.GetToken(h).ToString("X8");
    static string Method(MethodBase m) => $"{m.DeclaringType}::{m}";
    static string Signature(MethodBase m) => Hex(m.Module.ResolveSignature(m.MetadataToken));

    // Report the precise instantiation, base signature, and owner separately.
    // A raw MemberRef in Linq and its resolved CoreLib MethodDef need not match.
    static string Operand(MetadataReader md, int token)
    {
        EntityHandle h = MetadataTokens.EntityHandle(token);
        string Blob(BlobHandle blob) => Hex(md.GetBlobBytes(blob));
        string spec = "";
        if (h.Kind == HandleKind.MethodSpecification)
        {
            var row = md.GetMethodSpecification((MethodSpecificationHandle)h);
            h = row.Method;
            spec = $"args={Blob(row.Signature)} base={Token(h)} ";
        }
        if (h.Kind == HandleKind.MemberReference)
        {
            var row = md.GetMemberReference((MemberReferenceHandle)h);
            string owner = Token(row.Parent);
            if (row.Parent.Kind == HandleKind.TypeSpecification)
                owner += "/" + Blob(md.GetTypeSpecification((TypeSpecificationHandle)row.Parent).Signature);
            return $"{spec}owner={owner} ref={Blob(row.Signature)}";
        }
        if (h.Kind == HandleKind.MethodDefinition)
            return spec + "def=" + Blob(md.GetMethodDefinition((MethodDefinitionHandle)h).Signature);
        if (h.Kind == HandleKind.TypeSpecification)
            return "type=" + Blob(md.GetTypeSpecification((TypeSpecificationHandle)h).Signature);
        return h.Kind.ToString();
    }

    static string Decode(BinaryReader reader, OperandType operand, MethodBase caller,
                         MetadataReader md, List<string> sites, string location)
    {
        Stream stream = reader.BaseStream;
        switch (operand)
        {
            case OperandType.InlineNone: return "";
            case OperandType.ShortInlineVar: return reader.ReadByte().ToString();
            case OperandType.InlineVar: return reader.ReadUInt16().ToString();
            case OperandType.ShortInlineI: return reader.ReadSByte().ToString();
            case OperandType.InlineI: return reader.ReadInt32().ToString();
            case OperandType.InlineI8: return reader.ReadInt64().ToString();
            case OperandType.ShortInlineR: return reader.ReadSingle().ToString("R");
            case OperandType.InlineR: return reader.ReadDouble().ToString("R");
            case OperandType.ShortInlineBrTarget:
            case OperandType.InlineBrTarget:
                int distance = operand == OperandType.ShortInlineBrTarget ? reader.ReadSByte() : reader.ReadInt32();
                return $"IL_{stream.Position + distance:X4}";
            case OperandType.InlineSwitch:
                int count = reader.ReadInt32();
                if (count < 0 || count > (stream.Length - stream.Position) / 4)
                    throw new InvalidDataException(location);
                long end = stream.Position + 4L * count;
                var labels = new string[count];
                for (int i = 0; i < count; ++i) labels[i] = $"IL_{end + reader.ReadInt32():X4}";
                return string.Join(", ", labels);
            case OperandType.InlineString:
                int text = reader.ReadInt32();
                return $"{text:X8} {Linq.ResolveString(text)}";
            case OperandType.InlineMethod:
            case OperandType.InlineType:
            case OperandType.InlineField:
            case OperandType.InlineTok:
                int raw = reader.ReadInt32();
                string source = Operand(md, raw);
                var target = Linq.ResolveMember(raw, caller.DeclaringType.GetGenericArguments(), Args(caller));
                string id = $"{target.Module.Name}!{target.MetadataToken:X8}";
                string name = target is Type ? target.ToString() : $"{target.DeclaringType}::{target}";
                string signature = "";
                if (target is MethodBase method)
                {
                    signature = Signature(method);
                    Pending.Enqueue(method);
                }
                sites.Add($"{location}\t{raw:X8}\t{source}\t{id}\t{signature}\t{name}");
                return $"{raw:X8} {source} -> {id} {name}" + (signature.Length == 0 ? "" : $" sig={signature}");
            default: throw new InvalidDataException(location + " " + operand);
        }
    }

    static void Dump(MethodBase method, MetadataReader md, List<string> methods, List<string> sites)
    {
        if (method.ContainsGenericParameters) throw new InvalidDataException("Open method " + method);
        var body = method.GetMethodBody();
        string id = $"{method.Module.Name}!{method.MetadataToken:X8}";
        string flags = $"{(int)method.Attributes:X4}/{(int)method.MethodImplementationFlags:X4}";
        string generic = string.Join(",", Args(method).Select(t => t.ToString()));
        string locals = body != null && body.LocalSignatureMetadataToken != 0
            ? $"{body.LocalSignatureMetadataToken:X8}/{Hex(method.Module.ResolveSignature(body.LocalSignatureMetadataToken))}"
            : "";
        byte[] bytes = body?.GetILAsByteArray();
        string raw = bytes == null ? "no-body" : Hex(bytes);
        methods.Add($"{id}\t{Method(method)}\t{generic}\t{Signature(method)}\t{flags}\t{locals}\t{raw}");

        // Keep the full first-hop external bodies, even for the non-taken
        // Int64 vector branch. Only follow local Linq targets recursively.
        if (method.Module != Linq) return;
        if (bytes == null) throw new InvalidDataException("No IL on " + method);
        Console.WriteLine($"\n{id} {Method(method)} sig={Signature(method)} flags={flags}");
        Console.WriteLine("IL=" + raw);
        Console.WriteLine($"maxstack={body.MaxStackSize} initlocals={body.InitLocals} locals={locals} " +
                          string.Join(", ", body.LocalVariables));
        foreach (var e in body.ExceptionHandlingClauses)
            Console.WriteLine($"{e.Flags} try IL_{e.TryOffset:X4}..IL_{e.TryOffset+e.TryLength:X4} " +
                              $"handler IL_{e.HandlerOffset:X4}..IL_{e.HandlerOffset+e.HandlerLength:X4}");
        using var reader = new BinaryReader(new MemoryStream(bytes));
        while (reader.BaseStream.Position < bytes.Length)
        {
            string pos = $"IL_{reader.BaseStream.Position:X4}";
            ushort op = reader.ReadByte();
            if (op == 0xFE) op = (ushort)(0xFE00 | reader.ReadByte());
            var code = Codes[op];
            string location = $"{id}\t{generic}\t{pos}\t{code.Name}";
            string value = Decode(reader, code.OperandType, method, md, sites, location);
            Console.WriteLine($"{pos} {code.Name,-15} {value}".TrimEnd());
        }
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (args.Length != 1 || Environment.Version.ToString() != "10.0.14" ||
            RuntimeInformation.ProcessArchitecture != Architecture.X64 || !OperatingSystem.IsWindows())
            throw new InvalidOperationException("Requires Windows x64 .NET 10.0.14");
        foreach (var module in new[] {Linq, typeof(object).Module})
        {
            string path = Path.GetFullPath(Path.Combine(args[0], module.Name));
            if (!string.Equals(module.FullyQualifiedName, path, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Unexpected loaded implementation " + module.FullyQualifiedName);
            Console.WriteLine($"{module.Assembly.FullName} MVID={module.ModuleVersionId}");
        }
        using var pe = new PEReader(File.OpenRead(Linq.FullyQualifiedName));
        var md = pe.GetMetadataReader();
        var entry = typeof(Enumerable).GetMethod("Sum", new[] {typeof(IEnumerable<int>)});
        if (entry.MetadataToken != 0x0600010D || entry.ReturnType != typeof(int))
            throw new InvalidDataException("Wrong Sum overload");
        var methods = new List<string> {"definition\tclosed_method\tmethod_arguments\tsignature\tflags_impl\tlocals\til"};
        var sites = new List<string> {
            "caller\tmethod_arguments\toffset\topcode\toperand\tcaller_metadata\tresolved\tdefinition_signature\ttarget"
        };
        Pending.Enqueue(entry);
        while (Pending.TryDequeue(out var method))
        {
            if (Seen.Add(method)) Dump(method, md, methods, sites);
        }
        File.WriteAllLines("sum-methods.tsv", methods);
        File.WriteAllLines("sum-sites.tsv", sites);
    }
}
#endif
