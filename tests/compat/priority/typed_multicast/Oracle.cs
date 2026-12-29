extern alias West;
using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Only .NET runs the oracle. Match the exact call operands and MethodDef
// tokens against the original method bytes, including calls within CoreLib.
public static class Oracle
{
    private const BindingFlags Members = BindingFlags.DeclaredOnly | BindingFlags.Instance |
                                         BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;

    private static void Method(MethodBase method)
    {
        var type = method.DeclaringType!;
        Console.WriteLine("#\t" + type.Assembly.GetName().Name + "\t" + type.FullName + "::" +
            method.Name + "\t" + method.MetadataToken.ToString("X8") + "\t" +
            Convert.ToHexString(method.GetMethodBody()!.GetILAsByteArray()!));
    }

    private static void Definitions()
    {
        var cursor = typeof(Delegate.InvocationListEnumerator<>);
        Method(typeof(Delegate).GetMethod("EnumerateInvocationList", Members)!);
        Method(typeof(Delegate).GetMethod("op_Equality", Members)!);
        Method(typeof(MulticastDelegate).GetMethod("TryGetAt", Members)!);
        foreach (var method in cursor.GetMethods(Members)) Method(method);
        foreach (var method in cursor.GetConstructors(Members)) Method(method);
        foreach (var method in typeof(System.Runtime.CompilerServices.Unsafe).GetMethods(Members))
            if (method.Name == "As" && method.GetGenericArguments().Length == 1 &&
                method.GetParameters()[0].ParameterType == typeof(object)) Method(method);
        foreach (var type in new[] { typeof(Projects.Mailbox<>), typeof(West::Projects.Mailbox<>) })
        {
            foreach (var method in type.GetMethods(Members)) Method(method);
            foreach (var method in type.GetConstructors(Members)) Method(method);
        }
    }

    private static void Signatures()
    {
        using var input = File.OpenRead(typeof(Probe).Assembly.Location);
        using var pe = new PEReader(input);
        var reader = pe.GetMetadataReader();
        for (int i = 1; i <= reader.GetTableRowCount(TableIndex.TypeSpec); ++i)
        {
            var type = reader.GetTypeSpecification(MetadataTokens.TypeSpecificationHandle(i));
            Console.WriteLine("T\t" + Convert.ToHexString(reader.GetBlobBytes(type.Signature)));
        }
        for (int i = 1; i <= reader.GetTableRowCount(TableIndex.MethodSpec); ++i)
        {
            var handle = MetadataTokens.MethodSpecificationHandle(i);
            var spec = reader.GetMethodSpecification(handle);
            if (spec.Method.Kind != HandleKind.MemberReference) continue;
            var member = reader.GetMemberReference((MemberReferenceHandle)spec.Method);
            var name = reader.GetString(member.Name);
            if (name != "EnumerateInvocationList" && name != "CreateDelegate") continue;
            var blob = reader.GetBlobReader(spec.Signature);
            if (blob.ReadByte() != 10 || blob.ReadByte() != 1 ||
                blob.ReadByte() != 21 || blob.ReadByte() != 18) continue;
            var owner = reader.GetTypeReference((TypeReferenceHandle)blob.ReadTypeHandle());
            var origin = reader.GetAssemblyReference((AssemblyReferenceHandle)owner.ResolutionScope);
            Console.WriteLine("@\t" + MetadataTokens.GetToken(handle).ToString("X8") + "\t" + name +
                "\t" + reader.GetString(origin.Name) + "\t" + reader.GetString(owner.Name) +
                "\t" + Convert.ToHexString(reader.GetBlobBytes(spec.Signature)));
        }
    }

    private static void CollectToken(Type owner)
    {
        using var input = File.OpenRead(owner.Assembly.Location);
        using var pe = new PEReader(input);
        var reader = pe.GetMetadataReader();
        foreach (var handle in reader.MemberReferences)
        {
            var member = reader.GetMemberReference(handle);
            if (member.Parent.Kind != HandleKind.TypeReference || reader.GetString(member.Name) != "Collect")
                continue;
            var type = reader.GetTypeReference((TypeReferenceHandle)member.Parent);
            var assembly = reader.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
            if (reader.GetString(type.Namespace) != "System" || reader.GetString(type.Name) != "GC" ||
                reader.GetString(assembly.Name) != "System.Runtime" ||
                Convert.ToHexString(reader.GetBlobBytes(member.Signature)) != "000001")
                throw new InvalidDataException();
            Console.WriteLine("~\t" + owner.Assembly.GetName().Name + "\t" + MetadataTokens.GetToken(handle));
        }
    }

    public static void Main()
    {
        CollectToken(typeof(Probe));
        CollectToken(typeof(Projects.Mailbox<>));
        CollectToken(typeof(West::Projects.Mailbox<>));
        Definitions();
        Signatures();
        foreach (var method in typeof(Probe).GetMethods(Members))
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            Method(method);
            var fn = (Seed)method.CreateDelegate(typeof(Seed));
            Console.Write("Probe\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + fn(x));
            Console.WriteLine();
        }
    }
}
