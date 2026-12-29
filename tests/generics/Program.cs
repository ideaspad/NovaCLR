using System;
using System.IO;
using System.Reflection;

public static class Generic<T>
{
    public static U Pick<U>(T ignored, U value) => value;
    public static T Owner<U>(T value, U ignored) => value;
#if NEXT
    public static U Route<U>(T ignored, U left, U right) => right;
#else
    public static U Route<U>(T ignored, U left, U right) => left;
#endif
}

public static class ReferenceOwner<T> where T : class
{
    public static T Echo<U>(T value, U ignored) => value;
}

public static class Cases
{
    private static T Id<T>(T value) => value;
    private static U Pick<T, U>(T ignored, U value) => value;
    private static T Choose<T>(int flag, T left, T right) => flag == 0 ? left : right;
    private static T Reference<T>(T value) where T : class => value;
    private static T First<T>(T left, T right) => left;
    private static T Last<T>(T left, T right) => right;

    public static int Number(int x) => Id(x);
    public static object ObjectId(object x) => Id(x);
    public static int[] ArrayId(int[] x) => Id(x);
    public static int Project(object x, int y) => Pick(x, y);
    public static object Reverse(int x, object y) => Pick(x, y);
    public static int Same(int x, int y) => Pick(x, y);
    public static object Select(int f, object x, object y) => Choose(f, x, y);
    public static int SelectInt(int f, int x, int y) => Choose(f, x, y);
    public static object ClassOnly(object x) => Reference(x);
    public static int Left(int x, int y) => First(x, y);
    public static int Right(int x, int y) => Last(x, y);
    public static long Wide(long x) => Id(x);
    public static int GenericInt(int x) => Generic<int>.Pick(1, x);
    public static object GenericRef(int x, object y) => Generic<int>.Pick(x, y);
    public static int GenericReversed(object x, int y) => Generic<object>.Pick(x, y);
    public static object GenericBoth(object x, object y) => Generic<object>.Pick(x, y);
    public static object ReturnOwner(object x, int y) => Generic<object>.Owner(x, y);
    public static object ConstrainedOwner(object x, int y) => ReferenceOwner<object>.Echo(x, y);
    public static object Route(int f, object x, object y) => Generic<int>.Route(f, x, y);

    public static void Main()
    {
        var x = new object();
        var y = new object();
        int[] a = [7];
        Console.WriteLine($"{Number(-17)} {Project(x, 23)} {Same(4, 9)} {Left(3, 8)} {Right(3, 8)}");
        Console.WriteLine($"{ObjectId(x) == x} {ArrayId(a) == a} {Reverse(7, y) == y} {ClassOnly(x) == x}");
        Console.WriteLine($"{Select(0, x, y) == x} {Select(-1, x, y) == y} {SelectInt(0, 4, 7)} {SelectInt(2, 4, 7)}");
        Console.WriteLine($"{GenericInt(-15)} {GenericRef(3, x) == x} {GenericReversed(x, 21)} {GenericBoth(x, y) == y}");
        Console.WriteLine($"{ReturnOwner(x, 4) == x} {ConstrainedOwner(x, 2) == x} {Route(0, x, y) == y}");

        // Every fixture wrapper ends in exactly one call followed by ret.
        // Export the original MethodSpec and independently resolved MethodDef.
        using var output = File.CreateText("calls.txt");
        foreach (var method in typeof(Cases).GetMethods(BindingFlags.Public | BindingFlags.Static |
                                                         BindingFlags.DeclaredOnly))
        {
            if (method.Name == nameof(Main)) continue;
            byte[] il = method.GetMethodBody().GetILAsByteArray();
            if (il.Length < 6 || il[^6] != 0x28 || il[^1] != 0x2a)
                throw new InvalidDataException(method.Name);
            int token = BitConverter.ToInt32(il, il.Length - 5);
            var target = (MethodInfo)method.Module.ResolveMethod(token);
            if ((token >> 24) != 0x2b || target.ContainsGenericParameters)
                throw new InvalidDataException(method.Name);
            output.WriteLine($"{method.Name} {token} {target.GetGenericMethodDefinition().MetadataToken}");
        }
    }
}
