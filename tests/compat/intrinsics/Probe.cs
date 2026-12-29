using System;
using System.Buffers.Binary;
using System.Numerics;

public static class IntrinsicProbe
{
    public static int MathAbs(int x) => Math.Abs(x);
    public static int MathSign(int x) => Math.Sign(x);
    public static int MathMax(int x, int y) => Math.Max(x, y);
    public static int MathMin(int x, int y) => Math.Min(x, y);
    public static int MathClamp(int x, int min, int max) => Math.Clamp(x, min, max);

    public static int IntMin(int x, int y) => int.Min(x, y);
    public static int IntMax(int x, int y) => int.Max(x, y);
    public static int IntClamp(int x, int min, int max) => int.Clamp(x, min, max);
    public static int IntAbs(int x) => int.Abs(x);
    public static int IntSign(int x) => int.Sign(x);
    public static int IntCopySign(int x, int sign) => int.CopySign(x, sign);
    public static int IntLeadingZeroCount(int x) => int.LeadingZeroCount(x);
    public static int IntTrailingZeroCount(int x) => int.TrailingZeroCount(x);
    public static int IntPopCount(int x) => int.PopCount(x);
    public static int IntRotateLeft(int x, int count) => int.RotateLeft(x, count);
    public static int IntRotateRight(int x, int count) => int.RotateRight(x, count);
    public static int IntLog2(int x) => int.Log2(x);
    public static int IntIsPow2(int x) => int.IsPow2(x) ? 1 : 0;

    public static int BitLeadingZeroCount(int x) => BitOperations.LeadingZeroCount(unchecked((uint)x));
    public static int BitTrailingZeroCount(int x) => BitOperations.TrailingZeroCount(unchecked((uint)x));
    public static int BitPopCount(int x) => BitOperations.PopCount(unchecked((uint)x));
    public static int BitRotateLeft(int x, int count) => unchecked((int)BitOperations.RotateLeft((uint)x, count));
    public static int BitRotateRight(int x, int count) => unchecked((int)BitOperations.RotateRight((uint)x, count));
    public static int BitLog2(int x) => BitOperations.Log2(unchecked((uint)x));
    public static int BitRoundUpToPowerOf2(int x) => unchecked((int)BitOperations.RoundUpToPowerOf2((uint)x));
    public static int BitIsPow2(int x) => BitOperations.IsPow2(unchecked((uint)x)) ? 1 : 0;

    public static int ReverseSigned(int x) => BinaryPrimitives.ReverseEndianness(x);
    public static int ReverseUnsigned(int x) => unchecked((int)BinaryPrimitives.ReverseEndianness((uint)x));
}
