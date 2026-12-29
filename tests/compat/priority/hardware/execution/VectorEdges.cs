using System;
using System.Linq;
using System.Reflection;
using System.Runtime.Intrinsics;

if (Environment.Version.ToString() != "10.0.14" ||
    Environment.GetEnvironmentVariable("DOTNET_EnableHWIntrinsic") != "0" ||
    Vector64.IsHardwareAccelerated || Vector128.IsHardwareAccelerated ||
    Vector256.IsHardwareAccelerated || Vector512.IsHardwareAccelerated)
    throw new InvalidOperationException("Run the .NET 10.0.14 software reference.");

foreach (var method in typeof(VectorEdgeCases).GetMethods(BindingFlags.Public | BindingFlags.Static)
                                              .OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    var results = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(x => probe(x));
    Console.WriteLine($"VectorEdgeCases\t{method.Name}\t{string.Join("\t", results)}");
}

public static class VectorEdgeCases
{
    public static int MaxNaN(int x)
    {
        var payload = Vector64.Create(0x7fc00000 | (x & 0x003fffff)).AsSingle();
        return Vector64.Max(payload, Vector64.Create(3f)).AsInt32().ToScalar();
    }

    public static int MinNaN(int x)
    {
        var payload = Vector128.Create(0x7ff8000000000000L | (uint)x).AsDouble();
        var bits = Vector128.Min(Vector128.Create(9d), payload).AsInt64().ToScalar();
        return (int)(bits ^ (bits >> 32));
    }

    public static int MaxZero(int x)
    {
        var sign = Vector128.Create(x & int.MinValue).AsSingle();
        return Vector128.Max(Vector128.Create(-0.0f), sign).AsInt32().ToScalar();
    }

    public static int MinZero(int x)
    {
        var sign = Vector64.Create(x & int.MinValue).AsSingle();
        return Vector64.Min(sign, Vector64.Create(+0.0f)).AsInt32().ToScalar();
    }

    public static int AbsInteger(int x) => Vector256.Abs(Vector256.Create(x)).ToScalar();

    public static int AbsFloat(int x) =>
        Vector256.Abs(Vector256.Create(x).AsSingle()).AsInt32().ToScalar();

    // Combining two Vector64 halves separately differs from a left fold.
    public static int SumSingle(int x)
    {
        var source = Vector128.Create(16777216f, (float)(x & 7), -16777216f, 0.5f);
        return BitConverter.SingleToInt32Bits(Vector128.Sum(source));
    }

    public static int SumDouble(int x)
    {
        var source = Vector256.Create(9007199254740992d, (double)(x & 7), -9007199254740992d, 0.5d);
        return (int)(BitConverter.DoubleToInt64Bits(Vector256.Sum(source)) >> 32);
    }

    public static int DotSingle(int x)
    {
        var half = Vector128.Create(1e30f, 2f, -1e30f, 2f);
        var input = Vector256.Create(half, Vector128.CreateScalar((float)x));
        return BitConverter.SingleToInt32Bits(Vector256.Dot(input, Vector256.Create(3f)));
    }

    public static int DotDouble(int x)
    {
        var half = Vector256.Create(1e100, 2d, -1e100, 2d);
        var input = Vector512.Create(half, Vector256.CreateScalar((double)x));
        return (int)(BitConverter.DoubleToInt64Bits(Vector512.Dot(input, Vector512.Create(3d))) >> 32);
    }

    public static int SumZero(int x)
    {
        var value = Vector512.Create(x < 0 ? int.MinValue : x).AsSingle();
        return BitConverter.SingleToInt32Bits(Vector512.Sum(value));
    }

    public static int ShiftByte(int x) =>
        Vector64.ShiftLeft(Vector64.Create((byte)0x81), x).ToScalar();

    public static int ShiftShort(int x) =>
        Vector128.ShiftRightArithmetic(Vector128.Create((short)-23456), x).ToScalar();

    public static int ShiftUInt(int x) =>
        (int)Vector256.ShiftRightLogical(Vector256.Create(0x80000110u), x).ToScalar();

    public static int ShiftLong(int x)
    {
        long bits = Vector512.ShiftLeft(Vector512.Create(0x1111111122222222L), x).ToScalar();
        return (int)(bits ^ (bits >> 32));
    }

    public static int DivideZero(int x)
    {
        try
        {
            var denominators = Vector128.Create(1, 2, 3, x);
            return Vector128.Divide(Vector128.Create(42), denominators).ToScalar();
        }
        catch (DivideByZeroException) { return -701; }
    }

    public static int DivideOverflow(int x)
    {
        try { return Vector256.Divide(Vector256.Create(x), Vector256.Create(-1)).ToScalar(); }
        catch (OverflowException) { return -702; }
    }

    public static int DivideSmall(int x) =>
        Vector64.Divide(Vector64.Create((short)(short.MinValue + x)), Vector64.Create((short)-1)).ToScalar();

    public static int DivideLong(int x)
    {
        try { return (int)Vector512.Divide(Vector512.Create(long.MinValue), Vector512.Create((long)x)).ToScalar(); }
        catch (DivideByZeroException) { return -703; }
        catch (OverflowException) { return -704; }
    }

    public static int InvalidRead(int x)
    {
        try { return Vector64.Create(11, 99).GetElement(x); }
        catch (ArgumentOutOfRangeException ex) { return ex.ParamName == "index" ? 705 : -705; }
    }

    public static int InvalidWrite(int x)
    {
        try { return Vector128.Create(33).WithElement(x, 9).GetElement(0); }
        catch (ArgumentOutOfRangeException ex) { return ex.ParamName == "index" ? 706 : -706; }
    }

    public static int Shuffle(int x)
    {
        var source = Vector128.Create(x, 2, 7, 11);
        var indices = Vector128.Create(-1, 4, x, 0);
        var shuffled = Vector128.Shuffle(source, indices);
        return Vector128.Sum(shuffled);
    }

    public static int Narrow(int x)
    {
        var source = Vector128.Create(x, 65535, 32768, -32769);
        var packed = Vector128.Narrow(source, Vector128.Create(-x));
        return packed.ToScalar() ^ (packed.GetElement(7) << 16);
    }

    public static int Widen(int x)
    {
        var source = Vector256.Create((sbyte)x).WithElement(31, (sbyte)-128);
        var upper = Vector256.WidenUpper(source);
        return upper.GetElement(15) ^ (upper.ToScalar() << 16);
    }
}
