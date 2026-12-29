using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;
using System.Security;

namespace ScopeClient;

internal sealed class Context() : AssemblyLoadContext(isCollectible: true), IDisposable
{
    public Dictionary<string, Assembly> Shared { get; } = new();
    protected override Assembly? Load(AssemblyName name) => Shared.GetValueOrDefault(name.FullName);

    public Assembly Add(string path)
    {
        using var input = File.OpenRead(path);
        return LoadFromStream(input);
    }

    public void Dispose() => Unload();
}

internal static class Witness
{
    private static void Compare(string mode, Assembly bridge, Assembly target, string path)
    {
        using var context = new Context();
        context.Shared.Add(bridge.FullName!, bridge);
        bool split = mode == "split";
        if (split) context.Add(path);
        else context.Shared.Add(target.FullName!, target);
        var caller = context.Add(typeof(Witness).Assembly.Location);
        Type left = caller.GetType("ScopeClient.Derived", true)!.BaseType!;
        Type right = target.GetType("Contracts.Native", true)!;
        if ((left == right) == split || left.MetadataToken != right.MetadataToken ||
            left.Module.ModuleVersionId != right.Module.ModuleVersionId || left.FullName != right.FullName ||
            left.Assembly.FullName != right.Assembly.FullName)
        {
            throw new InvalidDataException("Unexpected Target binding");
        }

        var sites = caller.GetType("ScopeClient.Sites", true)!;
        foreach (var site in sites.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            byte[] il = site.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length < 6 || il[^6] != 0x28 || il[^1] != 0x2a) throw new InvalidDataException(site.Name);
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5, 4));
            Console.Write($"{mode} {site.Name} {token} ");
            try
            {
                var method = (MethodInfo)site.Module.ResolveMethod(token)!;
                var owner = method.DeclaringType!;
                if (owner.IsGenericType) owner.GetGenericTypeDefinition().MakeGenericType(owner.GetGenericArguments());
                if (method.IsGenericMethod) method.GetGenericMethodDefinition().MakeGenericMethod(method.GetGenericArguments());
                if (method.Module.Assembly != target || method.ContainsGenericParameters)
                    throw new InvalidDataException("Unexpected forwarded method");
                Console.WriteLine($"{owner.MetadataToken} {method.MetadataToken}");
            }
            catch (Exception error) when (error is ArgumentException or TypeLoadException or VerificationException)
            {
                Console.WriteLine("rejected");
            }
        }
    }

    internal static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version.Major != 10 || args.Length != 2) throw new InvalidDataException();
        using var provider = new Context();
        var target = provider.Add(args[1]);
        var bridge = provider.Add(args[0]);
        if (bridge.GetType("Contracts.Policy", true)!.Assembly != target) throw new InvalidDataException();
        foreach (string mode in new[] { "shared", "split", "restored" })
            Compare(mode, bridge, target, args[1]);
    }
}
