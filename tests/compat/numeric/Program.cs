using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Numerics;

// NovaCLR resolves these individual entry points from the very same DLL.
// They have no dependency on the SDK-only vector writer and its dispatch.
public static class Int32Calls
{
    public static int Abs(int x) => int.Abs(x);
    public static int Sign(int x) => int.Sign(x);
    public static int Max(int x, int y) => int.Max(x, y);
    public static int Min(int x, int y) => int.Min(x, y);
    public static int Clamp(int x, int y, int z) => int.Clamp(x, y, z);
    public static int CopySign(int x, int y) => int.CopySign(x, y);
}

// The .NET SDK process is only the independent oracle. It does not load NovaCLR.
internal static class Program
{
    private static int Evaluate(int op, int x, int y, int z)
    {
        unchecked
        {
            uint u = (uint)x;
            return op switch
            {
                1 => int.Abs(x),
                2 => int.Sign(x),
                3 => int.Max(x, y),
                4 => int.Min(x, y),
                5 => int.Clamp(x, y, z),
                6 => int.CopySign(x, y),
                7 => int.LeadingZeroCount(x),
                8 => int.TrailingZeroCount(x),
                9 => int.PopCount(x),
                10 => int.RotateLeft(x, y),
                11 => int.RotateRight(x, y),
                12 => int.Log2(x),
                13 => int.IsPow2(x) ? 1 : 0,
                14 => BitOperations.Log2(u),
                15 => BitOperations.IsPow2(u) ? 1 : 0,
                16 => (int)BitOperations.RoundUpToPowerOf2(u),
                17 => BinaryPrimitives.ReverseEndianness(x),
                _ => throw new InvalidOperationException()
            };
        }
    }

    private static void WriteVectors(TextWriter writer, int x, int y, int z)
    {
        for (int op = 1; op <= 17; ++op)
        {
            int value = 0;
            string error = "-";
            try
            {
                value = Evaluate(op, x, y, z);
            }
            catch (Exception ex) when (ex is OverflowException or ArgumentException)
            {
                error = ex.GetType().FullName;
            }
            writer.WriteLine($"{op} {x} {y} {z} {value} {error}");
        }
    }

    private static int Next(ref uint state)
    {
        state = unchecked(state * 1664525u + 1013904223u);
        return unchecked((int)state);
    }

    private static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine($"Microsoft .NET {Environment.Version} ({IntPtr.Size * 8}-bit)");
        using var writer = new StreamWriter(args[0]);
        int[] edges = [int.MinValue, int.MinValue + 1, -33, -32, -31, -1, 0, 1, 2, 3, 31, 32,
                       33, 0x12345678, 0x40000000, int.MaxValue];
        foreach (int x in edges)
        {
            foreach (int y in edges)
            {
                WriteVectors(writer, x, y, 0);
                WriteVectors(writer, x, y, y);
            }
        }
        uint state = 0x05edc0de;
        for (int i = 0; i < 4096; ++i)
        {
            WriteVectors(writer, Next(ref state), Next(ref state), Next(ref state));
        }
    }
}
