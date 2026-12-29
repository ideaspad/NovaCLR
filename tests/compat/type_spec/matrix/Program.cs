using System;
using System.Globalization;
using System.Reflection;

public struct Cell
{
    public int Value;
}

public static class MatrixCases
{
    public static int Address(int x)
    {
        int[,] grid = new int[2, 3];
        ref int last = ref grid[1, 2];
        last = x;
        last = unchecked(last + grid.GetLength(1));
        return grid[1, 2] ^ grid.GetLowerBound(0);
    }

    public static int ValueAddress(int x)
    {
        Cell[,] cells = new Cell[2, 3];
        cells[1, 2].Value = x;
        return cells[1, 2].Value ^ cells.GetUpperBound(1);
    }

    public static int Signed(int x)
    {
        long[,,] grid = new long[1, 2, 3];
        grid[0, 1, 2] = (long)x + 0x100000003L;
        return unchecked((int)grid[0, 1, 2]) ^ (grid.GetType() == typeof(long[,,]) ? 0x100 : 0);
    }

    public static int Unsigned(int x)
    {
        ulong[,] grid = new ulong[1, 2];
        grid[0, 1] = unchecked((ulong)x) ^ 0x8000000000000003UL;
        return unchecked((int)grid[0, 1]) ^ (grid.GetType() == typeof(ulong[,]) ? 0x200 : 0);
    }

    public static int Adjusted(int x)
    {
        Type t = typeof(string[,,,]);
        if (t != typeof(string[,]) || t.GetElementType() != typeof(string)) return -1;
        if (!t.IsVariableBoundArray || t.IsSZArray || !typeof(object[,]).IsAssignableFrom(t)) return -2;
        return x ^ t.GetArrayRank();
    }

    public static int General(int x)
    {
        Type t = typeof(uint[,,]);
        Type signed = typeof(int[,,,,]);
        if (t == typeof(uint[]) || t.IsSZArray || !t.IsVariableBoundArray) return -1;
        if (!t.IsAssignableFrom(typeof(uint[])) || typeof(uint[]).IsAssignableFrom(t)) return -2;
        if (signed == t || !signed.IsAssignableFrom(t) || signed.GetElementType() != typeof(int)) return -3;
        return x ^ t.GetArrayRank();
    }

    public static int Limit(int x)
    {
        Type t = typeof(byte[,,,]);
        return t.GetArrayRank() ^ x;
    }

    public static int Real(int x)
    {
        Type t = typeof(double[,]);
        Type v = typeof(double[]);
        if (t == v || t == typeof(float[,]) || t.GetElementType() != typeof(double)) return -1;
        if (!v.IsSZArray || t.IsSZArray || !t.IsVariableBoundArray || v.GetElementType() != typeof(double)) return -2;
        if (typeof(double).MakeArrayType() != v || !typeof(Array).IsAssignableFrom(t)) return -3;
        if (t.FullName != "System.Double[,]" || v.Name != "Double[]") return -4;
        return x ^ t.GetArrayRank() ^ (v.GetArrayRank() << 8);
    }

    public static int Recovery(int x) => x ^ 17;
}

internal static class Program
{
    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version.Major != 10 || typeof(Cell).MetadataToken != 0x02000002)
            throw new InvalidOperationException("check runtime and Cell TypeDef encoding");
        if (typeof(string[,,,]) != typeof(string[,]) ||
            typeof(uint[,,]) != typeof(uint).MakeArrayType(1) ||
            typeof(int[,,,,]) != typeof(int).MakeArrayType(1) ||
            typeof(byte[,,,]) != typeof(byte).MakeArrayType(32))
            throw new InvalidOperationException("fixture must be adjusted before running");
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
