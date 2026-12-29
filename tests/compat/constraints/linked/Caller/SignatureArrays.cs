using Components;
using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Reflection;

public static unsafe class ArraySites
{
    public static int Pointer() => Shared.Any<int*[]>();
    public static int Unsigned() => Shared.Any<uint*[]>();
    public static int Opaque() => Shared.Any<void*[]>();
    public static int Matrix() => Shared.Any<int*[,]>();
    public static int Double() => Shared.Any<int**[]>();
    public static int Jagged() => Shared.Any<void*[][]>();
    public static int Managed() => Shared.Any<delegate*<int, int>[]>();
    public static int Changed() => Shared.Any<delegate*<uint, int>[]>();
    public static int Native() => Shared.Any<delegate* unmanaged<int, int>[]>();
    public static int Cdecl() => Shared.Any<delegate* unmanaged[Cdecl]<int, int>[]>();
    public static int Stdcall() => Shared.Any<delegate* unmanaged[Stdcall]<int, int>[]>();
    public static int Modified() => Shared.Any<delegate* unmanaged[Cdecl, SuppressGCTransition]<int, int>[]>();
    public static int Reversed() => Shared.Any<delegate* unmanaged[SuppressGCTransition, Cdecl]<int, int>[]>();
    public static int Address() => Shared.Any<delegate*<ref int, ref int>[]>();
    public static int ReadOnly() => Shared.Any<delegate*<in int, ref readonly int>[]>();
    public static int Output() => Shared.Any<delegate*<out int, ref int>[]>();
    public static int Empty() => Shared.Any<delegate*<void>[]>();
    public static int Indirect() => Shared.Any<delegate*<int, int>*[]>();
    public static int Higher() => Shared.Any<delegate*<delegate*<int, int>, int>[]>();
    public static int Named() => Shared.Any<delegate*<ClientMarker, ClientChild>[]>();
    public static int Inverted() => Shared.Any<delegate*<ClientChild, ClientMarker>[]>();
    public static int Boxed() => Shared.Any<LocalBox<int*[]>>();
    public static int Integer() => Shared.Any<int[]>();
    public static int Word() => Shared.Any<nint[]>();
    public static int Objects() => Shared.Any<object[]>();
    public static int IndirectObjects() => Shared.Any<object[][]>();
    public static int Any() => Shared.Any<object>();
    public static int Base() => Shared.Any<Array>();
    public static int Enumerate() => Shared.Any<IEnumerable>();
    public static int Values() => Shared.Any<IEnumerable<object>>();
    public static int List() => Shared.Any<IList<nint>>();
}

public static unsafe class ArrayScope<T>
{
    public static int Exchange<U>() => Shared.Any<delegate*<T, U, T[]>[]>();
    public static int Check<U>() where U : class => 1;
}

internal static unsafe class SignatureArrays
{
    public static void Assign<T, U>() where T : U { }
    public static int Local() => ArrayScope<int*[]>.Check<delegate*<ref int, void>[]>();
    public static int Inherited() => ArrayLift<ClientMarker>.Read<int>();

    static MethodInfo Resolve(MethodInfo site, int token)
    {
        var method = (MethodInfo)site.Module.ResolveMethod(token, site.DeclaringType!.GetGenericArguments(),
            site.GetGenericArguments())!;
        var actual = method.GetGenericMethodDefinition().MakeGenericMethod(method.GetGenericArguments());
        if (actual.Module != method.Module || actual.MetadataToken != method.MetadataToken ||
            actual.DeclaringType != method.DeclaringType || !Equals(site.Invoke(null, null), method.Invoke(null, null)))
            throw new InvalidDataException($"Different closed declarations at {site.Name}: {method} / {actual}");
        return method;
    }

    public static void Compare(string path)
    {
        using var output = new StreamWriter(path);
        var sites = typeof(ArraySites).GetMethods(BindingFlags.Static | BindingFlags.Public);
        var assign = typeof(SignatureArrays).GetMethod(nameof(Assign))!;
        output.WriteLine($"{sites.Length} {assign.MetadataToken}");
        var types = new List<Type>();
        foreach (var site in sites)
        {
            int token = Program.SiteToken(site);
            var method = Resolve(site, token);
            if (method.DeclaringType != typeof(Shared)) throw new InvalidDataException();
            types.Add(method.GetGenericArguments()[0]);
            output.WriteLine($"{site.Name} {token} {method.MetadataToken}");
        }
        foreach (var source in types)
        foreach (var target in types)
        {
            bool pass = true;
            try { assign.MakeGenericMethod(source, target); }
            catch (ArgumentException) { pass = false; }
            output.WriteLine(pass ? 1 : 0);
        }
        var local = typeof(SignatureArrays).GetMethod(nameof(Local))!;
        int localToken = Program.SiteToken(local);
        var closed = Resolve(local, localToken);
        if (closed.DeclaringType != typeof(ArrayScope<int*[]>) ||
            closed.GetGenericArguments()[0] != typeof(delegate*<ref int, void>[])) throw new InvalidDataException();
        output.WriteLine($"{localToken} {closed.MetadataToken}");
        foreach (var site in new[] {
            typeof(ArrayScope<int>).GetMethod("Exchange")!.MakeGenericMethod(typeof(uint)),
            typeof(ArrayScope<uint>).GetMethod("Exchange")!.MakeGenericMethod(typeof(int)) })
        {
            int token = Program.SiteToken(site);
            var method = Resolve(site, token);
            var pointer = method.GetGenericArguments()[0].GetElementType()!;
            var slots = pointer.GetFunctionPointerParameterTypes();
            Type a = site.DeclaringType!.GetGenericArguments()[0], b = site.GetGenericArguments()[0];
            if (slots.Length != 2 || slots[0] != a || slots[1] != b ||
                pointer.GetFunctionPointerReturnType() != a.MakeArrayType()) throw new InvalidDataException();
            output.WriteLine($"{token} {method.MetadataToken} {(a == typeof(int) ? 0 : 1)}");
        }
    }

    public static void Projection(string path)
    {
        var site = typeof(SignatureArrays).GetMethod(nameof(Inherited))!;
        int token = Program.SiteToken(site);
        var method = Resolve(site, token);
        var owner = method.DeclaringType!;
        var types = owner.GetGenericArguments();
        if (owner.GetGenericTypeDefinition() != typeof(PairSlots<,>) || types[1] != typeof(ClientMarker) ||
            types[0] != typeof(delegate* unmanaged[Cdecl, SuppressGCTransition]<Native, ClientMarker, int>[]))
            throw new InvalidDataException();
        File.WriteAllText(path, $"{token} {method.MetadataToken} {owner.MetadataToken}");
    }
}
