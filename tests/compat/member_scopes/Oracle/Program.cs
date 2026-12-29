using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

sealed class Scope(string name) : AssemblyLoadContext(name, isCollectible: true)
{
    private readonly Dictionary<string, Assembly> borrowed = new();

    public void Share(Assembly assembly) => borrowed.Add(assembly.GetName().Name!, assembly);

    protected override Assembly? Load(AssemblyName name) => borrowed.GetValueOrDefault(name.Name!);

    public Assembly Read(string file)
    {
        using var bytes = File.OpenRead(Path.Combine(AppContext.BaseDirectory, file));
        return LoadFromStream(bytes);
    }
}

static class Program
{
    private const BindingFlags PublicStatic = BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly;

    private static void Check(bool shared)
    {
        var origin = new Scope("origin");
        var ownerData = origin.Read("Data.dll");
        var provider = origin.Read("Provider.dll");
        var visitor = new Scope("visitor");
        visitor.Share(provider);
        if (shared) visitor.Share(ownerData);
        var visitorData = shared ? ownerData : visitor.Read("Data.dll");
        var consumer = visitor.Read("Consumer.dll");
        var localTag = visitorData.GetType("Sample.Family+Tag", true)!;
        var providerTag = ownerData.GetType("Sample.Family+Tag", true)!;
        if (localTag.Module.ModuleVersionId != providerTag.Module.ModuleVersionId ||
            localTag.MetadataToken != providerTag.MetadataToken || (localTag == providerTag) != shared)
        {
            throw new InvalidDataException("unexpected Data identity");
        }

        var methods = consumer.GetType("Sample.Calls", true)!.GetMethods(PublicStatic);
        var targets = provider.GetType("Sample.Bridge", true)!.GetMethods(PublicStatic)
            .Concat(consumer.GetType("Sample.Local`1", true)!.MakeGenericType(typeof(int)).GetMethods(PublicStatic))
            .Concat(provider.GetType("Sample.Remote`1", true)!.MakeGenericType(localTag).GetMethods(PublicStatic));
        foreach (var method in methods.OrderBy(m => m.MetadataToken))
        {
            var il = method.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length is not (6 or 7) || il[^6] != 0x28 || il[^1] != 0x2a ||
                (il.Length == 7 && il[0] != 0x02))
            {
                throw new InvalidDataException("expected a single direct call");
            }
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5));
            var parameters = method.GetParameters().Select(p => p.ParameterType);
            var match = targets.SingleOrDefault(m => m.Name == method.Name && m.ReturnType == method.ReturnType &&
                m.GetParameters().Select(p => p.ParameterType).SequenceEqual(parameters));
            string key = $"{(shared ? "shared" : "split")} {token}";
            try
            {
                var resolved = method.Module.ResolveMethod(token);
                if (match is null || resolved != match)
                {
                    throw new InvalidDataException("unexpected MemberRef resolution");
                }
            }
            catch (MissingMethodException) when (match is null)
            {
                Console.WriteLine($"{key} missing");
                continue;
            }
            var signature = Convert.ToHexString(match.Module.ResolveSignature(match.MetadataToken));
            var mvid = Convert.ToHexString(match.Module.ModuleVersionId.ToByteArray());
            Console.WriteLine($"{key} {mvid} {match.DeclaringType!.MetadataToken} {match.MetadataToken} " +
                $"{(int)match.Attributes} {(int)match.GetMethodImplementationFlags()} {signature}");
        }
        origin.Unload();
        visitor.Unload();
    }

    public static void Main()
    {
        Check(false);
        Check(true);
    }
}
