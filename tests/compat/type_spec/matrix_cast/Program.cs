extern alias North;
extern alias South;

using System;
using First = North::Mirror.Entry;
using Second = South::Mirror.Entry;
using System.Globalization;
using System.Reflection;

public struct Cell
{
    public int Value;
}

public struct Other
{
    public int Value;
}

public static class Owner<T>
{
    public static Type Grid() => typeof(T[,]);
    public static T[,] Pass(T[,] value) => value;
}

public static class MatrixCases
{
    private static bool Is<T>(Array value) => value is T[,];
    private static T[,] Cast<T>(Array value) => (T[,])value;
    private static T[,] Relay<T>(T[,] value) => Cast<T>(value);
    private static T Echo<T>(T value) => value;
    private static T Forward<T>(T value) => Echo(value);
    private static Type Grid<T>() => typeof(T[,]);
    private static Type Any<T>() => typeof(T);
    private static Type Cube<T>() => typeof(T[,,]);

    public static int GenericCast(int x)
    {
        int[,] a = new int[2, 3];
        a[1, 2] = x;
        if (!Is<int>(a) || Is<long>(a) || Is<ulong>(a) || Is<int>(null)) return -1;
        if (Is<int>(new int[1, 2, 3]) || Is<int>(new int[2])) return -2;
        return Relay(a)[1, 2] ^ Cast<int>(a).Rank;
    }

    public static int Reduced(int x)
    {
        long[,] a = new long[1, 2];
        a[0, 1] = x;
        if (Is<int>(a) || !Is<ulong>(a) || !Is<long>(a)) return -1;
        ulong[,] b = Cast<ulong>(a);
        if (b.GetType() != typeof(long[,]) || b.GetType() == typeof(ulong[,])) return -2;
        return unchecked((int)b[0, 1]) ^ Relay(b).Length;
    }

    public static int InvalidCast(int x)
    {
        try
        {
            if (Cast<long>(null) != null) return -1;
            return Cast<long>(new int[1, 2]).Length;
        }
        catch (InvalidCastException)
        {
            return x ^ 17;
        }
    }

    public static int Argument(int x)
    {
        int[,] a = new int[1, 2];
        a[0, 1] = x;
        long[,,] b = new long[2, 1, 3];
        b[1, 0, 2] = (long)x + 5L;
        ulong[,] c = new ulong[2, 1];
        c[1, 0] = unchecked((ulong)x);
        if (Forward(a).Rank != 2 || Forward(b).Rank != 3 || Forward(c).Rank != 2) return -1;
        return unchecked(Forward(a)[0, 1] + (int)Forward(b)[1, 0, 2] + (int)Forward(c)[1, 0]);
    }

    public static int GenericHandle(int x)
    {
        Type a = Grid<int>();
        Type b = Grid<ulong>();
        Type c = Grid<long>();
        if (a != typeof(int[,]) || b != typeof(ulong[,]) || c != typeof(long[,])) return -1;
        if (b == c || !c.IsAssignableFrom(b) || a.IsAssignableFrom(b)) return -2;
        if (Cube<int>() == a || Cube<long>().GetElementType() != typeof(long)) return -3;
        return x ^ a.GetArrayRank() ^ (Cube<ulong>().GetArrayRank() << 8);
    }

    public static int Reflected(int x)
    {
        Type a = Grid<uint>();
        Type b = Grid<double>();
        if (a != typeof(uint[,]) || b != typeof(double[,]) || b.GetElementType() != typeof(double)) return -1;
        if (!a.IsAssignableFrom(Grid<int>()) || a == Grid<int>()) return -2;
        if (!Grid<object>().IsAssignableFrom(Grid<string>()) || Grid<object>().IsAssignableFrom(a)) return -3;
        return x ^ b.GetArrayRank();
    }

    public static int LocalStruct(int x)
    {
        Cell[,] cells = new Cell[2, 3];
        cells[1, 2].Value = x;
        if (Grid<Cell>() != cells.GetType() || Grid<Other>() == Grid<Cell>()) return -1;
        if (Grid<Other>().IsAssignableFrom(Grid<Cell>())) return -2;
        return Forward(cells)[1, 2].Value ^ cells.Length;
    }

    public static int Declaring(int x)
    {
        if (Owner<int>.Grid() != Grid<int>() || Owner<ulong>.Grid() != Grid<ulong>()) return -1;
        int[,] a = new int[2, 3];
        a[1, 1] = x;
        return Owner<int>.Pass(a)[1, 1] ^ a.Length;
    }

    public static int DirectHandle(int x)
    {
        if (Any<int[,]>() != Grid<int>() || Any<Cell[,]>() != Grid<Cell>()) return -1;
        if (Any<ulong[,,]>() != Cube<ulong>() || Any<ulong[,]>() == Grid<long>()) return -2;
        return x ^ Any<Cell[,]>().GetArrayRank();
    }

    public static int Projected(int x)
    {
        Array a = new int[2, 3];
        if (!(a is uint[,]) || a is byte[,] || a is double[,] || a is object[,]) return -1;
        if (!Is<uint>(a) || Is<bool>(a) || Is<string>(a) || Is<float>(a)) return -2;
        if (((uint[,])a).GetType() != typeof(int[,])) return -3;
        try
        {
            return ((double[,])a).Length;
        }
        catch (InvalidCastException)
        {
            return x ^ a.Length;
        }
    }

    public static int Cross(int x)
    {
        Type a = typeof(First[,]);
        Type b = typeof(Second[,]);
        if (a == b || a.IsAssignableFrom(b) || b.IsAssignableFrom(a)) return -1;
        if (a.FullName != b.FullName || a.FullName != "Mirror.Entry[,]") return -2;
        if (a.GetElementType() != typeof(First) || b.GetElementType() != typeof(Second)) return -3;
        if (a.GetElementType() == b.GetElementType() || typeof(First) == typeof(Second)) return -4;
        if (a == typeof(First[,,]) || a.GetArrayRank() != 2 || typeof(Second[,,]).GetArrayRank() != 3) return -5;
        if (!a.IsVariableBoundArray || a.IsSZArray || !typeof(Array).IsAssignableFrom(a)) return -6;
        if (typeof(object[,]).IsAssignableFrom(a) || a.IsAssignableFrom(typeof(Cell[,]))) return -7;
        return x ^ a.GetArrayRank() ^ (b.GetArrayRank() << 9);
    }

    public static int Recovery(int x) => x ^ 23;
}

public static class Remaining
{
    public static int Instance(int x)
    {
        int[,] a = new int[2, 3];
        Type t = typeof(int[,]);
        if (!t.IsInstanceOfType(a) || t.IsInstanceOfType(null) || t.IsInstanceOfType(new int[1, 1, 1])) return -1;
        if (!typeof(uint[,]).IsInstanceOfType(a) || typeof(double[,]).IsInstanceOfType(a)) return -2;
        return x ^ t.GetArrayRank();
    }

}

internal static class Program
{
    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version.Major != 10) throw new InvalidOperationException("requires .NET 10");
        if (typeof(First).MetadataToken != typeof(Second).MetadataToken ||
            typeof(First).Module.ModuleVersionId == typeof(Second).Module.ModuleVersionId ||
            typeof(First).FullName != typeof(Second).FullName)
            throw new InvalidOperationException("expected same-name, same-token structs in separate images");
        if (Remaining.Instance(1) != MatrixCases.GenericCast(1))
            throw new InvalidOperationException("IsInstanceOfType disagrees with generic type test");
        int[] inputs = [int.MinValue, -31, -1, 0, 1, 97, int.MaxValue];
        foreach (MethodInfo method in typeof(MatrixCases).GetMethods(BindingFlags.DeclaredOnly |
                                                                    BindingFlags.Public | BindingFlags.Static))
        {
            var target = method.CreateDelegate<Func<int, int>>();
            Console.Write(method.Name);
            foreach (int x in inputs) Console.Write($" {x} {target(x)}");
            Console.WriteLine();
        }
    }
}
