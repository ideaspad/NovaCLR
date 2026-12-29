extern alias remote;

using System;
using System.Runtime.CompilerServices;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security;
using R = remote::Contracts;

namespace Contracts;

internal static class Witness
{
    private static readonly Module Caller = typeof(Witness).Module;
    private static readonly Module Target = typeof(R.Policy).Module;

    private static readonly Type[] NestedTypes =
    [
        typeof(Environment.SpecialFolder), typeof(Environment.SpecialFolderOption),
        typeof(ConfiguredTaskAwaitable.ConfiguredTaskAwaiter),
        typeof(ConfiguredTaskAwaitable<int>.ConfiguredTaskAwaiter),
        typeof(ConfiguredTaskAwaitable<string>.ConfiguredTaskAwaiter),
        typeof(ConfiguredTaskAwaitable<Native>.ConfiguredTaskAwaiter),
        typeof(ConfiguredTaskAwaitable<R.Native>.ConfiguredTaskAwaiter),
        typeof(R.Envelope<R.Native>.Payload<Environment.SpecialFolder>),
        typeof(R.Envelope<Derived>.Payload<Environment.SpecialFolder>)
    ];

    private static readonly Type[] Candidates =
    [
        typeof(Derived), typeof(Child), typeof(Abstract), typeof(Private), typeof(Family.Nested),
        typeof(Local<int>), typeof(Local<string>), typeof(Local<Derived>), typeof(Local<R.Native>),
        typeof(Wrong), typeof(Mixed), typeof(Value), typeof(Plain), typeof(Choice), typeof(Native),
        typeof(ICallback<int>), typeof(IMarker), typeof(Base<int>),
        typeof(R.Native), typeof(R.ICallback<int>), typeof(R.IMarker), typeof(R.Wrapper<Derived>),
        typeof(int), typeof(string)
    ];

    // Vary the declaring and method arguments independently. WrongBase and
    // WrongCallback differ from the expected projection by one module only.
    private static readonly Type[] Keys =
    [
        typeof(int), typeof(string), typeof(Native), typeof(R.Native), typeof(Base<int>), typeof(R.Base<int>)
    ];

    private static readonly Type[] Relays =
    [
        typeof(ILayer<int>), typeof(IRelay<string>), typeof(IRelay<Native>), typeof(IRelay<R.Native>),
        typeof(IRelay<Base<int>>), typeof(IRelay<R.Base<int>>), typeof(R.IRelay<R.Native>),
        typeof(Outer<Native>.Inner<R.Native>), typeof(WrongBase<int>), typeof(WrongCallback<int>)
    ];

    // The two Native and Base definitions have coincident TypeDef rows.
    // Only the target base is a valid contravariant widening of R.Native.
    private static readonly Type[] CollectionTypes =
    [
        typeof(R.Ordering<R.Native>), typeof(Ordering<R.Native>), typeof(Ordering<R.Base<int>>),
        typeof(Ordering<Native>), typeof(Ordering<Base<int>>), typeof(Ordering<int>),
        typeof(R.IEquality<R.Native>), typeof(IEquality<R.Native>), typeof(IEquality<R.Base<int>>),
        typeof(IEquality<Native>), typeof(IEquality<Base<int>>), typeof(IEquality<int>),
        typeof(R.IWritable<R.Native>), typeof(IWritable<R.Native>), typeof(IWritable<R.Base<int>>),
        typeof(IWritable<Native>), typeof(IWritable<Base<int>>), typeof(IWritable<int>),
        typeof(R.IReadable<R.Native>), typeof(IReadable<R.Native>), typeof(IReadable<R.Base<int>>),
        typeof(IReadable<Native>), typeof(IReadable<Base<int>>), typeof(IReadable<int>)
    ];

    private static readonly Type[] MapTypes =
    [
        typeof(R.IMapSource<int, R.Native>), typeof(IMapSource<int, R.Native>), typeof(IMapSource<int, Native>),
        typeof(IMapSource<int, R.Base<int>>), typeof(IMapSource<R.Native, int>),
        typeof(IMapSource<string, R.Native>), typeof(IMapSource<int, int>),
        typeof(R.IReadOnlyMapSource<int, R.Native>), typeof(IReadOnlyMapSource<int, R.Native>),
        typeof(IReadOnlyMapSource<int, Native>), typeof(IReadOnlyMapSource<int, R.Base<int>>),
        typeof(IReadOnlyMapSource<R.Native, int>), typeof(IReadOnlyMapSource<string, R.Native>),
        typeof(IReadOnlyMapSource<int, int>), typeof(IPairs<int, R.Native>), typeof(IPairs<int, Native>),
        typeof(IObjects), typeof(IShadow)
    ];

    private static IEnumerable<Type[]> Choices(int size, Type[] candidates)
    {
        if (size == 0)
        {
            yield return [];
            yield break;
        }
        if (size > 2) throw new InvalidDataException();
        foreach (Type first in candidates)
        {
            if (size == 1) yield return [first];
            else foreach (Type second in candidates) yield return [first, second];
        }
    }

    private static readonly Dictionary<Type, int> TargetReferences = ReadReferences(Target);

    private static bool FromCaller(Type type)
    {
        var definition = type.IsConstructedGenericType ? type.GetGenericTypeDefinition() : type;
        return type.Module == Caller ||
            (type.IsNested && type.Module == typeof(int).Module && !TargetReferences.ContainsKey(definition)) ||
            Array.Exists(type.GetGenericArguments(), FromCaller);
    }

    private static Dictionary<Type, int> ReadReferences(Module module)
    {
        using var input = File.OpenRead(module.FullyQualifiedName);
        using var pe = new PEReader(input);
        var references = new Dictionary<Type, int>();
        foreach (var handle in pe.GetMetadataReader().TypeReferences)
        {
            int token = MetadataTokens.GetToken(handle);
            var type = module.ResolveType(token);
            if (type.Module == Target || (type.IsNested && type.Module == typeof(int).Module))
                references.Add(type, token);
        }
        return references;
    }

    // Compare raw tokens in their owning module. A projected reference to a
    // target type is distinct from a definition with that name in the caller.
    private static void WriteType(TextWriter log, Type type, Dictionary<Type, int> references, bool source)
    {
        var definition = type.IsConstructedGenericType ? type.GetGenericTypeDefinition() : type;
        int token = type == typeof(int) ? -1 : type == typeof(string) ? -2 :
            (source && definition.Module == Target) || definition.Module == typeof(int).Module
                ? references[definition] : definition.MetadataToken;
        Type[] children = type.GetGenericArguments();
        log.Write($" {token} {(type.IsValueType ? 1 : 0)} {children.Length}");
        foreach (var child in children) WriteType(log, child, references, source);
    }

    private static void WriteArgs(TextWriter log, Type[] types, Dictionary<Type, int> references, bool source)
    {
        log.Write($" {types.Length}");
        foreach (var type in types) WriteType(log, type, references, source);
    }

    private static MethodInfo Resolve(int token, Type[] types, Type[] methods)
    {
        var method = (MethodInfo)Caller.ResolveMethod(token, types, methods)!;
        var owner = method.DeclaringType!;
        if (owner.IsGenericType) owner.GetGenericTypeDefinition().MakeGenericType(owner.GetGenericArguments());
        if (method.IsGenericMethod) method.GetGenericMethodDefinition().MakeGenericMethod(method.GetGenericArguments());
        if (method.Module != Target || method.ContainsGenericParameters) throw new InvalidDataException();
        return method;
    }

    internal static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version.Major != 10) throw new InvalidDataException();
        bool nested = args.Length == 2 && args[1] == "nested";
        bool alternate = args.Length == 2 && args[1] == "alternate";
        foreach (Type local in new[] { typeof(IMarker), typeof(ICallback<>), typeof(Base<>), typeof(Native) })
        {
            Type external = Target.GetType(local.FullName!, true)!;
            if (external.MetadataToken != local.MetadataToken || external == local)
                throw new InvalidDataException($"Expected coincident tokens for {local.FullName}");
        }

        if (!alternate && !nested) File.WriteAllText(args[0] + ".corelib", typeof(object).Assembly.Location);
        using var log = new StreamWriter(args[0]);
        var references = ReadReferences(Caller);
        log.WriteLine($"{Convert.ToHexString(Caller.ModuleVersionId.ToByteArray())} " +
                      $"{Convert.ToHexString(Target.ModuleVersionId.ToByteArray())}");
        int accepts = 0, rejects = 0;
        Type[] groups = nested ? [typeof(Nested<>), typeof(NestedCalls)] : alternate ? [typeof(Concrete)]
            : [typeof(Concrete), typeof(Variable), typeof(Forward<>), typeof(Projection<>), typeof(Collections), typeof(Maps)];
        foreach (Type group in groups)
        foreach (var site in group.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            byte[] il = site.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length < 6 || il[^6] != 0x28 || il[^1] != 0x2a) throw new InvalidDataException(site.Name);
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5, 4));
            int accepted = 0, refused = 0;
            bool projection = group == typeof(Projection<>);
            Type[] methodTypes = nested ? NestedTypes : group == typeof(Maps) ? MapTypes :
                group == typeof(Collections) ? CollectionTypes : projection ? Relays : Candidates;
            foreach (var types in Choices(group.GetGenericArguments().Length, nested ? NestedTypes : projection ? Keys : Candidates))
            foreach (var methods in Choices(site.GetGenericArguments().Length, methodTypes))
            {
                log.Write($"{group.Name}.{site.Name} {token}");
                WriteArgs(log, types, references, true);
                WriteArgs(log, methods, references, true);
                MethodInfo method;
                try
                {
                    method = Resolve(token, types, methods);
                }
                catch (Exception error) when (error is ArgumentException or TypeLoadException or VerificationException)
                {
                    ++refused;
                    log.WriteLine(" 0");
                    continue;
                }
                ++accepted;
                Type owner = method.DeclaringType!;
                Type[] declaring = owner.GetGenericArguments(), actual = method.GetGenericArguments();
                bool fromCaller = Array.Exists(declaring, FromCaller) || Array.Exists(actual, FromCaller);
                log.Write($" 1 {method.MetadataToken} {owner.MetadataToken} {(fromCaller ? 1 : 0)}");
                var scope = fromCaller ? references : TargetReferences;
                WriteArgs(log, declaring, scope, fromCaller);
                WriteArgs(log, actual, scope, fromCaller);
                log.WriteLine();
            }
            if (group == typeof(Concrete) || group == typeof(NestedCalls))
            {
                bool changed = alternate && site.Name is "Inherited" or "Owner" or "Both" or "MixedOwner" or "Layer";
                if (refused != (changed ? 1 : 0)) throw new InvalidDataException(site.Name);
            }
            else if (projection && (accepted != 8 || refused != 52)) throw new InvalidDataException(site.Name);
            else if (accepted == 0 || refused == 0) throw new InvalidDataException(site.Name);
            accepts += accepted;
            rejects += refused;
            Console.WriteLine($"{group.Name}.{site.Name} accepted={accepted} rejected={refused}");
        }
        Console.WriteLine($"runtime={Environment.Version} accepted={accepts} rejected={rejects}");
    }
}
