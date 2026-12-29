extern alias Mid;
extern alias End;
extern alias Shadow;
using System;
using System.Buffers.Binary;
using System.IO;
using System.Reflection;
using Left = Mid::Shared.Tag;
using Right = End::Shared.Tag;

using FakePair = Shadow::System.ValueTuple<Mid::Shared.Tag, Local>;
using FakeOptional = Shadow::System.Nullable<Local>;

public struct Local { }

public static class Sites
{
    public static int PairLocal() => Lookup<Local>.Pair<(Left, Local)>();
    public static int PairOther() => Lookup<Local>.Pair<(Right, Local)>();
    public static int PairOrder() => Lookup<Local>.Pair<(Local, Left)>();
    public static int MaybeLocal() => Lookup<Local>.Maybe<(Local, Left)?>();
    public static int MaybeOther() => Lookup<Local>.Maybe<(Local, Right)?>();
    public static int MaybeUnwrap() => Lookup<Local>.Maybe<(Local, Left)>();
    public static int PairShared() => Lookup<Right>.Pair<(Left, Right)>();
    public static int PairTwin() => Lookup<Right>.Pair<(Left, Left)>();
    public static int MaybeShared() => Lookup<Right>.Maybe<(Right, Left)?>();
    public static int MaybeTwin() => Lookup<Right>.Maybe<(Left, Left)?>();
    public static int PairNested() => Lookup<(Right, Left)?>.Pair<(Left, (Right, Left)?)>();
    public static int PairInner() => Lookup<(Right, Left)?>.Pair<(Left, (Left, Right)?)>();
    public static int MaybeNested() => Lookup<(Right, Left)?>.Maybe<((Right, Left)?, Left)?>();
    public static int MaybeInner() => Lookup<(Right, Left)?>.Maybe<((Left, Right)?, Left)?>();
    public static int PairImpostor() => Lookup<Local>.Pair<FakePair>();
    public static int MaybeImpostor() => Lookup<Local>.Maybe<Shadow::System.Nullable<(Local, Left)>>();
    public static int FakeInner() => Lookup<Local>.Maybe<Shadow::System.ValueTuple<Local, Left>?>();
    public static int PairContained() => Lookup<FakePair>.Pair<(Left, FakePair)>();
    public static int MaybeContained() => Lookup<FakeOptional>.Maybe<(FakeOptional, Left)?>();
}

internal static class Program
{
    static string Shape(Type type)
    {
        string head = type.Assembly.GetName().Name + "/" + type.Namespace + "." + type.Name;
        if (!type.IsGenericType) return head;
        return head + "<" + string.Join(",", Array.ConvertAll(type.GetGenericArguments(), Shape)) + ">";
    }

    public static void Main(string[] args)
    {
        if (typeof(Left).FullName != typeof(Right).FullName || typeof(Left) == typeof(Right) ||
            typeof(Left).MetadataToken != typeof(Right).MetadataToken) throw new InvalidDataException("nominal control");
        if (typeof(FakePair).GetGenericTypeDefinition().FullName != typeof(ValueTuple<,>).FullName ||
            typeof(FakeOptional).GetGenericTypeDefinition().FullName != typeof(Nullable<>).FullName ||
            typeof(FakePair).Assembly == typeof(ValueTuple).Assembly) throw new InvalidDataException("shadow control");
        Console.WriteLine($"runtime={Environment.Version} tag={typeof(Left).MetadataToken:X8}");
        var path = args[0];
        File.Copy(typeof(object).Assembly.Location, path + ".core");
        File.Copy(Assembly.Load("System.Runtime").Location, path + ".runtime");
        using var writer = new StreamWriter(path);
        foreach (var site in typeof(Sites).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            var il = site.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length != 6 || il[0] != 0x28 || il[^1] != 0x2a) throw new InvalidDataException(site.Name);
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(1));
            if ((token >> 24) != 43) throw new InvalidDataException();
            writer.Write($"{site.Name} {token} ");
            try
            {
                var method = (MethodInfo)site.Module.ResolveMethod(token)!;
                var owner = method.DeclaringType!;
                if (owner.GetGenericTypeDefinition() != typeof(End::Contracts.Root<,>)) throw new InvalidDataException();
                var types = owner.GetGenericArguments();
                var methods = method.GetGenericArguments();
                owner.GetGenericTypeDefinition().MakeGenericType(types);
                method.GetGenericMethodDefinition().MakeGenericMethod(methods);
                int result = (int)site.Invoke(null, null)!;
                if (result != (method.Name == "Pair" ? 31 : 37)) throw new InvalidDataException();
                writer.WriteLine($"{method.MetadataToken} {owner.MetadataToken} {Shape(types[0])} {Shape(types[1])} {Shape(methods[0])}");
            }
            catch (Exception e) when (e is ArgumentException or TypeLoadException or System.Security.VerificationException)
            {
                writer.WriteLine("0");
            }
        }
    }
}
