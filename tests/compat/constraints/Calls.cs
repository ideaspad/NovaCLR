using System;
using System.Buffers.Binary;
using System.IO;
using System.Reflection;

public sealed class LocalFailure : Exception
{
    private LocalFailure() { }
    private static LocalFailure GenericFactory<T>() => new LocalFailure();
    public static LocalFailure CreateFromString() => GenericFactory<string>();
}

namespace Impostor { public class Exception { } }

public static class FailureConstraints
{
    public static void Fault<T>() where T : Exception { }
    public static void Construct<T>() where T : Exception, new() { }
}

public class Domain<T> where T : Parent
{
    public static int Pick<U>(T first, U next) where U : T => 1;
    public static int Pick<U>(int x) where U : ISource<T> => 2;
    public static int Pick<U>(string s) where U : ISink<T> => 3;

    public class Inner<U> where U : T
    {
        public static int Require<V>() where V : ISource<U> => 4;
    }
}

public static class Helpers
{
    public static int Identity<T>() => 0;
    public static int Nested<T, U>() where T : ISource<ISource<U>> => 1;
    public static int Bound<T>() where T : IComparable<T> => 2;
    public static int Newable<T>() where T : new() => 3;
    public static int TupleBound<T>() where T : struct, System.Runtime.CompilerServices.ITuple,
        IComparable<T>, IEquatable<T> => 4;
}

public class ArrayOwner<T> where T : class
{
    public static int AcceptArray<U>() where U : T => 5;
}

public static class Sites<T> where T : Parent
{
    public static int Struct<U>() where U : struct => Probe.Scalar<U>(3);
    public static int Direct<U>() => Helpers.Identity<U>();
    public static int Typed<U>() => Helpers.Identity<OnlyParent<T>>();
    public static int Comparable<U>() where U : IComparable<U> => Helpers.Bound<U>();
    public static int Nested<U>() where U : T => Helpers.Nested<Deep<U>, T>();
    public static int Pair<U>(T first, U next) where U : T => Domain<T>.Pick<U>(first, next);
    public static int Source<U>() where U : ISource<T> => Domain<T>.Pick<U>(7);
    public static int Sink<U>() where U : ISink<T> => Domain<T>.Pick<U>("str");
    public static int Inner<U>() where U : T => Domain<T>.Inner<U>.Require<Mid<U>>();
    public static int Newable<U>() where U : new() => Helpers.Newable<U>();
    public static int AsNullable<U>() where U : struct => Helpers.Identity<U?>();
    public static int NestedNullable<U>() where U : struct => Helpers.Identity<Mid<U?>>();
    public static int IntArray<U>() => Helpers.Identity<int[]>();
    public static int DataArray<U>() => Helpers.Identity<Data[]>();
    public static int ArrayBound<U>() => ArrayOwner<int[]>.AcceptArray<int[]>();
    public static int ArrayElement<U>() => Helpers.Identity<U[]>();
    public static int EmptyTuple<U>() => Helpers.TupleBound<ValueTuple>();
    public static int PairTuple<U>() => Helpers.TupleBound<(T, U)>();
    public static int OptionalPair<U>() => Helpers.Identity<(T, U)?>();
    public static int OptionalItem<U>() where U : struct => Helpers.TupleBound<(T, U?)>();
    public static int ValueRest<U>() where U : struct => Helpers.TupleBound<ValueTuple<T, T, T, T, T, T, T, U>>();
    public static int NestedRest<U>() => Helpers.TupleBound<(T, U, T, U, T, U, T, U, T)>();
}

static class Calls
{
    public static void Compare(string path)
    {
        if (LocalFailure.CreateFromString().GetType() != typeof(LocalFailure)) throw new InvalidDataException();
        using (var failures = new StreamWriter(path + ".exceptions"))
        foreach (var method in typeof(FailureConstraints).GetMethods(BindingFlags.Public | BindingFlags.Static))
        foreach (var type in new[] { typeof(LocalFailure), typeof(Exception), typeof(Impostor.Exception), typeof(object) })
        {
            bool pass = true;
            try { method.MakeGenericMethod(type); }
            catch (ArgumentException) { pass = false; }
            int code = type == typeof(Exception) ? -5 : type == typeof(object) ? -3 : type.MetadataToken;
            failures.WriteLine($"{method.MetadataToken} 1 {code} -3 {(pass ? 1 : 0)}");
        }
        Type[] types = [typeof(int), typeof(string), typeof(object), typeof(Parent), typeof(Child),
            typeof(Other.Parent), typeof(Mid<Parent>), typeof(Mid<Child>), typeof(Feed<Child>),
            typeof(Leaf), typeof(Data), typeof(OnlyParent<Child>), typeof(int?), typeof(Data?),
            typeof(int[]), typeof(Data[])];
        var references = FrameworkVariance.References();
        using var output = new StreamWriter(path);
        foreach (var caller in typeof(Sites<>).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            var il = caller.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length < 6 || il[^6] != 0x28 || il[^1] != 0x2a) throw new InvalidDataException();
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5, 4));
            if ((token >> 24) != 43) throw new InvalidDataException();
            int valid = 0, rejected = 0;
            Type[] argumentsToTry = caller.Name == nameof(Sites<Parent>.ArrayElement)
                ? [typeof(int), typeof(Data)] : types;
            foreach (var type in types)
            foreach (var method in argumentsToTry)
            {
                output.Write($"{caller.Name} {token}");
                Program.Encode(output, type);
                Program.Encode(output, method);
                try
                {
                    var result = (MethodInfo)caller.Module.ResolveMethod(token, [type], [method])!;
                    var owner = result.DeclaringType!;
                    Type[] declaring = owner.GetGenericArguments();
                    Type[] arguments = result.GetGenericArguments();
                    if (owner.IsGenericType) owner.GetGenericTypeDefinition().MakeGenericType(declaring);
                    result.GetGenericMethodDefinition().MakeGenericMethod(arguments);
                    output.Write($" 1 {result.MetadataToken} {owner.MetadataToken} {declaring.Length} {arguments.Length}");
                    foreach (var arg in declaring) Program.Encode(output, arg, references);
                    foreach (var arg in arguments) Program.Encode(output, arg, references);
                    ++valid;
                }
                catch (Exception e) when (e is ArgumentException or TypeLoadException or
                    System.Security.VerificationException)
                {
                    output.Write(" 0");
                    ++rejected;
                }
                output.WriteLine();
            }
            Console.WriteLine($"call {caller.Name} valid={valid} rejected={rejected}");
        }
    }
}
