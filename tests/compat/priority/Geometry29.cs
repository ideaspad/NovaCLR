using System;
using System.Numerics;

public static class Geometry29Cases
{
    private static int Mix(Vector2 v)
    {
        int h = BitConverter.SingleToInt32Bits(v[0]);
        h = unchecked(h * 31 + BitConverter.SingleToInt32Bits(v[1]));
        return h;
    }

    public static int Vector2Group0(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Mix(new Vector2(f)));
        x = unchecked(x * 31 + Mix(new Vector2(f, 2f)));
        x = unchecked(x * 31 + Mix(Vector2.Abs(a)));
        x = unchecked(x * 31 + Mix(Vector2.Add(a, b)));
        x = unchecked(x * 31 + (Vector2.All(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.AllWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector2.AndNot(a, b)));
        x = unchecked(x * 31 + (Vector2.Any(a, 2f) ? 1 : 0));
        return x;
    }

    public static int Vector2Group1(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        var c = new Vector2(0.5f);
        x = unchecked(x * 31 + (Vector2.AnyWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector2.BitwiseAnd(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.BitwiseOr(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.Clamp(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector2.ClampNative(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector2.ConditionalSelect(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector2.CopySign(a, b)));
        x = unchecked(x * 31 + Vector2.Count(a, 2f));
        return x;
    }

    public static int Vector2Group2(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Vector2.CountWhereAllBitsSet(a));
        x = unchecked(x * 31 + Mix(Vector2.Create(f)));
        x = unchecked(x * 31 + Mix(Vector2.Create(f, 2f)));
        x = unchecked(x * 31 + Mix(Vector2.CreateScalar(f)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector2.Cross(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.DegreesToRadians(a)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector2.Distance(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector2.DistanceSquared(a, b)));
        return x;
    }

    public static int Vector2Group3(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Mix(Vector2.Divide(a, 2f)));
        x = unchecked(x * 31 + Mix(Vector2.Divide(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector2.Dot(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.Equals(a, b)));
        x = unchecked(x * 31 + (a.Equals((object)b) ? 1 : 0));
        x = unchecked(x * 31 + (a.Equals(b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.EqualsAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.EqualsAny(a, b) ? 1 : 0));
        return x;
    }

    public static int Vector2Group4(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        var c = new Vector2(0.5f);
        x = unchecked(x * 31 + Mix(Vector2.FusedMultiplyAdd(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector2.GreaterThan(a, b)));
        x = unchecked(x * 31 + (Vector2.GreaterThanAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.GreaterThanAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector2.GreaterThanOrEqual(a, b)));
        x = unchecked(x * 31 + (Vector2.GreaterThanOrEqualAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.GreaterThanOrEqualAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Vector2.IndexOf(a, 2f));
        return x;
    }

    public static int Vector2Group5(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        x = unchecked(x * 31 + Vector2.IndexOfWhereAllBitsSet(a));
        x = unchecked(x * 31 + Mix(Vector2.IsEvenInteger(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsFinite(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsInfinity(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsInteger(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsNaN(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsNegative(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsNegativeInfinity(a)));
        return x;
    }

    public static int Vector2Group6(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        x = unchecked(x * 31 + Mix(Vector2.IsNormal(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsOddInteger(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsPositive(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsPositiveInfinity(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsSubnormal(a)));
        x = unchecked(x * 31 + Mix(Vector2.IsZero(a)));
        x = unchecked(x * 31 + Vector2.LastIndexOf(a, 2f));
        x = unchecked(x * 31 + Vector2.LastIndexOfWhereAllBitsSet(a));
        return x;
    }

    public static int Vector2Group7(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        var c = new Vector2(0.5f);
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a.Length()));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a.LengthSquared()));
        x = unchecked(x * 31 + Mix(Vector2.Lerp(a, b, 0.25f)));
        x = unchecked(x * 31 + Mix(Vector2.Lerp(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector2.LessThan(a, b)));
        x = unchecked(x * 31 + (Vector2.LessThanAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.LessThanAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector2.LessThanOrEqual(a, b)));
        return x;
    }

    public static int Vector2Group8(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + (Vector2.LessThanOrEqualAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.LessThanOrEqualAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector2.Max(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MaxMagnitude(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MaxMagnitudeNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MaxNative(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MaxNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.Min(a, b)));
        return x;
    }

    public static int Vector2Group9(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Mix(Vector2.MinMagnitude(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MinMagnitudeNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MinNative(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.MinNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.Multiply(f, b)));
        x = unchecked(x * 31 + Mix(Vector2.Multiply(a, 2f)));
        x = unchecked(x * 31 + Mix(Vector2.Multiply(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.Negate(a)));
        return x;
    }

    public static int Vector2Group10(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + (Vector2.None(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector2.NoneWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector2.Normalize(a)));
        x = unchecked(x * 31 + Mix(Vector2.OnesComplement(a)));
        x = unchecked(x * 31 + Mix(Vector2.RadiansToDegrees(a)));
        x = unchecked(x * 31 + Mix(Vector2.Reflect(a, b)));
        x = unchecked(x * 31 + Mix(Vector2.Round(a)));
        x = unchecked(x * 31 + Mix(Vector2.SquareRoot(a)));
        return x;
    }

    public static int Vector2Group11(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Mix(Vector2.Subtract(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector2.Sum(a)));
        x = unchecked(x * 31 + Mix(Vector2.Truncate(a)));
        x = unchecked(x * 31 + Mix(Vector2.Xor(a, b)));
        x = unchecked(x * 31 + Mix(a + b));
        x = unchecked(x * 31 + Mix(a & b));
        x = unchecked(x * 31 + Mix(a | b));
        x = unchecked(x * 31 + Mix(a / 2f));
        return x;
    }

    public static int Vector2Group12(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Mix(a / b));
        x = unchecked(x * 31 + (a == b ? 1 : 0));
        x = unchecked(x * 31 + Mix(a ^ b));
        x = unchecked(x * 31 + (a != b ? 1 : 0));
        x = unchecked(x * 31 + Mix(a << x));
        x = unchecked(x * 31 + Mix(f * b));
        x = unchecked(x * 31 + Mix(a * 2f));
        x = unchecked(x * 31 + Mix(a * b));
        return x;
    }

    public static int Vector2Group13(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        var b = new Vector2(2f, -1f);
        x = unchecked(x * 31 + Mix(~a));
        x = unchecked(x * 31 + Mix(a >> x));
        x = unchecked(x * 31 + Mix(a - b));
        x = unchecked(x * 31 + Mix(-a));
        x = unchecked(x * 31 + Mix(+a));
        x = unchecked(x * 31 + Mix(a >>> x));
        x = unchecked(x * 31 + Mix(Vector2.AllBitsSet));
        x = unchecked(x * 31 + Mix(Vector2.E));
        return x;
    }

    public static int Vector2Group14(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector2(f, -2f);
        x = unchecked(x * 31 + Mix(Vector2.Epsilon));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a[1]));
        x = unchecked(x * 31 + Mix(Vector2.NaN));
        x = unchecked(x * 31 + Mix(Vector2.NegativeInfinity));
        x = unchecked(x * 31 + Mix(Vector2.NegativeZero));
        x = unchecked(x * 31 + Mix(Vector2.One));
        x = unchecked(x * 31 + Mix(Vector2.Pi));
        x = unchecked(x * 31 + Mix(Vector2.PositiveInfinity));
        return x;
    }

    public static int Vector2Group15(int x)
    {
        x = unchecked(x * 31 + Mix(Vector2.Tau));
        x = unchecked(x * 31 + Mix(Vector2.UnitX));
        x = unchecked(x * 31 + Mix(Vector2.UnitY));
        x = unchecked(x * 31 + Mix(Vector2.Zero));
        return x;
    }

    public static int Vector2Special(int x)
    {
        var v = new Vector2(float.NaN);
        var w = Vector2.NaN;
        int mask = Mix(Vector2.IsNaN(v)) ^ Mix(Vector2.IsNegative(Vector2.NegativeZero));
        return mask + (v.Equals(w) ? 1 : 0) + (v == w ? 2 : 0) + (v.Equals((object)w) ? 4 : 0);
    }

    private static int Mix(Vector3 v)
    {
        int h = BitConverter.SingleToInt32Bits(v[0]);
        h = unchecked(h * 31 + BitConverter.SingleToInt32Bits(v[1]));
        h = unchecked(h * 31 + BitConverter.SingleToInt32Bits(v[2]));
        return h;
    }

    public static int Vector3Group0(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Mix(new Vector3(f)));
        x = unchecked(x * 31 + Mix(new Vector3(Vector2.One, 2f)));
        x = unchecked(x * 31 + Mix(new Vector3(f, 2f, -3f)));
        x = unchecked(x * 31 + Mix(Vector3.Abs(a)));
        x = unchecked(x * 31 + Mix(Vector3.Add(a, b)));
        x = unchecked(x * 31 + (Vector3.All(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector3.AllWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.AndNot(a, b)));
        return x;
    }

    public static int Vector3Group1(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        var c = new Vector3(0.5f);
        x = unchecked(x * 31 + (Vector3.Any(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector3.AnyWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.BitwiseAnd(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.BitwiseOr(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.Clamp(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector3.ClampNative(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector3.ConditionalSelect(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector3.CopySign(a, b)));
        return x;
    }

    public static int Vector3Group2(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Vector3.Count(a, 2f));
        x = unchecked(x * 31 + Vector3.CountWhereAllBitsSet(a));
        x = unchecked(x * 31 + Mix(Vector3.Create(f)));
        x = unchecked(x * 31 + Mix(Vector3.Create(Vector2.One, 2f)));
        x = unchecked(x * 31 + Mix(Vector3.Create(f, 2f, -3f)));
        x = unchecked(x * 31 + Mix(Vector3.CreateScalar(f)));
        x = unchecked(x * 31 + Mix(Vector3.Cross(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.DegreesToRadians(a)));
        return x;
    }

    public static int Vector3Group3(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector3.Distance(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector3.DistanceSquared(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.Divide(a, 2f)));
        x = unchecked(x * 31 + Mix(Vector3.Divide(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector3.Dot(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.Equals(a, b)));
        x = unchecked(x * 31 + (a.Equals((object)b) ? 1 : 0));
        x = unchecked(x * 31 + (a.Equals(b) ? 1 : 0));
        return x;
    }

    public static int Vector3Group4(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        var c = new Vector3(0.5f);
        x = unchecked(x * 31 + (Vector3.EqualsAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector3.EqualsAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.FusedMultiplyAdd(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector3.GreaterThan(a, b)));
        x = unchecked(x * 31 + (Vector3.GreaterThanAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector3.GreaterThanAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.GreaterThanOrEqual(a, b)));
        x = unchecked(x * 31 + (Vector3.GreaterThanOrEqualAll(a, b) ? 1 : 0));
        return x;
    }

    public static int Vector3Group5(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + (Vector3.GreaterThanOrEqualAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Vector3.IndexOf(a, 2f));
        x = unchecked(x * 31 + Vector3.IndexOfWhereAllBitsSet(a));
        x = unchecked(x * 31 + Mix(Vector3.IsEvenInteger(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsFinite(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsInfinity(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsInteger(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsNaN(a)));
        return x;
    }

    public static int Vector3Group6(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        x = unchecked(x * 31 + Mix(Vector3.IsNegative(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsNegativeInfinity(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsNormal(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsOddInteger(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsPositive(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsPositiveInfinity(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsSubnormal(a)));
        x = unchecked(x * 31 + Mix(Vector3.IsZero(a)));
        return x;
    }

    public static int Vector3Group7(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        var c = new Vector3(0.5f);
        x = unchecked(x * 31 + Vector3.LastIndexOf(a, 2f));
        x = unchecked(x * 31 + Vector3.LastIndexOfWhereAllBitsSet(a));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a.Length()));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a.LengthSquared()));
        x = unchecked(x * 31 + Mix(Vector3.Lerp(a, b, 0.25f)));
        x = unchecked(x * 31 + Mix(Vector3.Lerp(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector3.LessThan(a, b)));
        x = unchecked(x * 31 + (Vector3.LessThanAll(a, b) ? 1 : 0));
        return x;
    }

    public static int Vector3Group8(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + (Vector3.LessThanAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.LessThanOrEqual(a, b)));
        x = unchecked(x * 31 + (Vector3.LessThanOrEqualAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector3.LessThanOrEqualAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.Max(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MaxMagnitude(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MaxMagnitudeNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MaxNative(a, b)));
        return x;
    }

    public static int Vector3Group9(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Mix(Vector3.MaxNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.Min(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MinMagnitude(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MinMagnitudeNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MinNative(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.MinNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.Multiply(f, b)));
        x = unchecked(x * 31 + Mix(Vector3.Multiply(a, 2f)));
        return x;
    }

    public static int Vector3Group10(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Mix(Vector3.Multiply(a, b)));
        x = unchecked(x * 31 + Mix(Vector3.Negate(a)));
        x = unchecked(x * 31 + (Vector3.None(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector3.NoneWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector3.Normalize(a)));
        x = unchecked(x * 31 + Mix(Vector3.OnesComplement(a)));
        x = unchecked(x * 31 + Mix(Vector3.RadiansToDegrees(a)));
        x = unchecked(x * 31 + Mix(Vector3.Reflect(a, b)));
        return x;
    }

    public static int Vector3Group11(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Mix(Vector3.Round(a)));
        x = unchecked(x * 31 + Mix(Vector3.SquareRoot(a)));
        x = unchecked(x * 31 + Mix(Vector3.Subtract(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector3.Sum(a)));
        x = unchecked(x * 31 + Mix(Vector3.Truncate(a)));
        x = unchecked(x * 31 + Mix(Vector3.Xor(a, b)));
        x = unchecked(x * 31 + Mix(a + b));
        x = unchecked(x * 31 + Mix(a & b));
        return x;
    }

    public static int Vector3Group12(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Mix(a | b));
        x = unchecked(x * 31 + Mix(a / 2f));
        x = unchecked(x * 31 + Mix(a / b));
        x = unchecked(x * 31 + (a == b ? 1 : 0));
        x = unchecked(x * 31 + Mix(a ^ b));
        x = unchecked(x * 31 + (a != b ? 1 : 0));
        x = unchecked(x * 31 + Mix(a << x));
        x = unchecked(x * 31 + Mix(f * b));
        return x;
    }

    public static int Vector3Group13(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        var b = new Vector3(2f, -1f, 3f);
        x = unchecked(x * 31 + Mix(a * 2f));
        x = unchecked(x * 31 + Mix(a * b));
        x = unchecked(x * 31 + Mix(~a));
        x = unchecked(x * 31 + Mix(a >> x));
        x = unchecked(x * 31 + Mix(a - b));
        x = unchecked(x * 31 + Mix(-a));
        x = unchecked(x * 31 + Mix(+a));
        x = unchecked(x * 31 + Mix(a >>> x));
        return x;
    }

    public static int Vector3Group14(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector3(f, -2f, 0f);
        x = unchecked(x * 31 + Mix(Vector3.AllBitsSet));
        x = unchecked(x * 31 + Mix(Vector3.E));
        x = unchecked(x * 31 + Mix(Vector3.Epsilon));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a[1]));
        x = unchecked(x * 31 + Mix(Vector3.NaN));
        x = unchecked(x * 31 + Mix(Vector3.NegativeInfinity));
        x = unchecked(x * 31 + Mix(Vector3.NegativeZero));
        x = unchecked(x * 31 + Mix(Vector3.One));
        return x;
    }

    public static int Vector3Group15(int x)
    {
        x = unchecked(x * 31 + Mix(Vector3.Pi));
        x = unchecked(x * 31 + Mix(Vector3.PositiveInfinity));
        x = unchecked(x * 31 + Mix(Vector3.Tau));
        x = unchecked(x * 31 + Mix(Vector3.UnitX));
        x = unchecked(x * 31 + Mix(Vector3.UnitY));
        x = unchecked(x * 31 + Mix(Vector3.UnitZ));
        x = unchecked(x * 31 + Mix(Vector3.Zero));
        return x;
    }

    public static int Vector3Special(int x)
    {
        var v = new Vector3(float.NaN);
        var w = Vector3.NaN;
        int mask = Mix(Vector3.IsNaN(v)) ^ Mix(Vector3.IsNegative(Vector3.NegativeZero));
        return mask + (v.Equals(w) ? 1 : 0) + (v == w ? 2 : 0) + (v.Equals((object)w) ? 4 : 0);
    }

    private static int Mix(Vector4 v)
    {
        int h = BitConverter.SingleToInt32Bits(v[0]);
        h = unchecked(h * 31 + BitConverter.SingleToInt32Bits(v[1]));
        h = unchecked(h * 31 + BitConverter.SingleToInt32Bits(v[2]));
        h = unchecked(h * 31 + BitConverter.SingleToInt32Bits(v[3]));
        return h;
    }

    public static int Vector4Group0(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(new Vector4(f)));
        x = unchecked(x * 31 + Mix(new Vector4(Vector3.One, 2f)));
        x = unchecked(x * 31 + Mix(new Vector4(Vector2.One, 2f, -3f)));
        x = unchecked(x * 31 + Mix(new Vector4(f, 2f, -3f, 4f)));
        x = unchecked(x * 31 + Mix(Vector4.Abs(a)));
        x = unchecked(x * 31 + Mix(Vector4.Add(a, b)));
        x = unchecked(x * 31 + (Vector4.All(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.AllWhereAllBitsSet(a) ? 1 : 0));
        return x;
    }

    public static int Vector4Group1(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        var c = new Vector4(0.5f);
        x = unchecked(x * 31 + Mix(Vector4.AndNot(a, b)));
        x = unchecked(x * 31 + (Vector4.Any(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.AnyWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector4.BitwiseAnd(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.BitwiseOr(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.Clamp(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector4.ClampNative(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector4.ConditionalSelect(a, b, c)));
        return x;
    }

    public static int Vector4Group2(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.CopySign(a, b)));
        x = unchecked(x * 31 + Vector4.Count(a, 2f));
        x = unchecked(x * 31 + Vector4.CountWhereAllBitsSet(a));
        x = unchecked(x * 31 + Mix(Vector4.Create(f)));
        x = unchecked(x * 31 + Mix(Vector4.Create(Vector3.One, 2f)));
        x = unchecked(x * 31 + Mix(Vector4.Create(Vector2.One, 2f, -3f)));
        x = unchecked(x * 31 + Mix(Vector4.Create(f, 2f, -3f, 4f)));
        x = unchecked(x * 31 + Mix(Vector4.CreateScalar(f)));
        return x;
    }

    public static int Vector4Group3(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.Cross(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.DegreesToRadians(a)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector4.Distance(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector4.DistanceSquared(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.Divide(a, 2f)));
        x = unchecked(x * 31 + Mix(Vector4.Divide(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector4.Dot(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.Equals(a, b)));
        return x;
    }

    public static int Vector4Group4(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        var c = new Vector4(0.5f);
        x = unchecked(x * 31 + (a.Equals((object)b) ? 1 : 0));
        x = unchecked(x * 31 + (a.Equals(b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.EqualsAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.EqualsAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector4.FusedMultiplyAdd(a, b, c)));
        x = unchecked(x * 31 + Mix(Vector4.GreaterThan(a, b)));
        x = unchecked(x * 31 + (Vector4.GreaterThanAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.GreaterThanAny(a, b) ? 1 : 0));
        return x;
    }

    public static int Vector4Group5(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.GreaterThanOrEqual(a, b)));
        x = unchecked(x * 31 + (Vector4.GreaterThanOrEqualAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.GreaterThanOrEqualAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Vector4.IndexOf(a, 2f));
        x = unchecked(x * 31 + Vector4.IndexOfWhereAllBitsSet(a));
        x = unchecked(x * 31 + Mix(Vector4.IsEvenInteger(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsFinite(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsInfinity(a)));
        return x;
    }

    public static int Vector4Group6(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        x = unchecked(x * 31 + Mix(Vector4.IsInteger(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsNaN(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsNegative(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsNegativeInfinity(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsNormal(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsOddInteger(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsPositive(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsPositiveInfinity(a)));
        return x;
    }

    public static int Vector4Group7(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        var c = new Vector4(0.5f);
        x = unchecked(x * 31 + Mix(Vector4.IsSubnormal(a)));
        x = unchecked(x * 31 + Mix(Vector4.IsZero(a)));
        x = unchecked(x * 31 + Vector4.LastIndexOf(a, 2f));
        x = unchecked(x * 31 + Vector4.LastIndexOfWhereAllBitsSet(a));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a.Length()));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a.LengthSquared()));
        x = unchecked(x * 31 + Mix(Vector4.Lerp(a, b, 0.25f)));
        x = unchecked(x * 31 + Mix(Vector4.Lerp(a, b, c)));
        return x;
    }

    public static int Vector4Group8(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.LessThan(a, b)));
        x = unchecked(x * 31 + (Vector4.LessThanAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.LessThanAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector4.LessThanOrEqual(a, b)));
        x = unchecked(x * 31 + (Vector4.LessThanOrEqualAll(a, b) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.LessThanOrEqualAny(a, b) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector4.Max(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MaxMagnitude(a, b)));
        return x;
    }

    public static int Vector4Group9(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.MaxMagnitudeNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MaxNative(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MaxNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.Min(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MinMagnitude(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MinMagnitudeNumber(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MinNative(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.MinNumber(a, b)));
        return x;
    }

    public static int Vector4Group10(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.Multiply(f, b)));
        x = unchecked(x * 31 + Mix(Vector4.Multiply(a, 2f)));
        x = unchecked(x * 31 + Mix(Vector4.Multiply(a, b)));
        x = unchecked(x * 31 + Mix(Vector4.Negate(a)));
        x = unchecked(x * 31 + (Vector4.None(a, 2f) ? 1 : 0));
        x = unchecked(x * 31 + (Vector4.NoneWhereAllBitsSet(a) ? 1 : 0));
        x = unchecked(x * 31 + Mix(Vector4.Normalize(a)));
        x = unchecked(x * 31 + Mix(Vector4.OnesComplement(a)));
        return x;
    }

    public static int Vector4Group11(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(Vector4.RadiansToDegrees(a)));
        x = unchecked(x * 31 + Mix(Vector4.Round(a)));
        x = unchecked(x * 31 + Mix(Vector4.SquareRoot(a)));
        x = unchecked(x * 31 + Mix(Vector4.Subtract(a, b)));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(Vector4.Sum(a)));
        x = unchecked(x * 31 + Mix(Vector4.Truncate(a)));
        x = unchecked(x * 31 + Mix(Vector4.Xor(a, b)));
        x = unchecked(x * 31 + Mix(a + b));
        return x;
    }

    public static int Vector4Group12(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(a & b));
        x = unchecked(x * 31 + Mix(a | b));
        x = unchecked(x * 31 + Mix(a / 2f));
        x = unchecked(x * 31 + Mix(a / b));
        x = unchecked(x * 31 + (a == b ? 1 : 0));
        x = unchecked(x * 31 + Mix(a ^ b));
        x = unchecked(x * 31 + (a != b ? 1 : 0));
        x = unchecked(x * 31 + Mix(a << x));
        return x;
    }

    public static int Vector4Group13(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        var b = new Vector4(2f, -1f, 3f, 4f);
        x = unchecked(x * 31 + Mix(f * b));
        x = unchecked(x * 31 + Mix(a * 2f));
        x = unchecked(x * 31 + Mix(a * b));
        x = unchecked(x * 31 + Mix(~a));
        x = unchecked(x * 31 + Mix(a >> x));
        x = unchecked(x * 31 + Mix(a - b));
        x = unchecked(x * 31 + Mix(-a));
        x = unchecked(x * 31 + Mix(+a));
        return x;
    }

    public static int Vector4Group14(int x)
    {
        float f = (x & 7) + 0.5f;
        var a = new Vector4(f, -2f, 0f, -4f);
        x = unchecked(x * 31 + Mix(a >>> x));
        x = unchecked(x * 31 + Mix(Vector4.AllBitsSet));
        x = unchecked(x * 31 + Mix(Vector4.E));
        x = unchecked(x * 31 + Mix(Vector4.Epsilon));
        x = unchecked(x * 31 + BitConverter.SingleToInt32Bits(a[1]));
        x = unchecked(x * 31 + Mix(Vector4.NaN));
        x = unchecked(x * 31 + Mix(Vector4.NegativeInfinity));
        x = unchecked(x * 31 + Mix(Vector4.NegativeZero));
        return x;
    }

    public static int Vector4Group15(int x)
    {
        x = unchecked(x * 31 + Mix(Vector4.One));
        x = unchecked(x * 31 + Mix(Vector4.Pi));
        x = unchecked(x * 31 + Mix(Vector4.PositiveInfinity));
        x = unchecked(x * 31 + Mix(Vector4.Tau));
        x = unchecked(x * 31 + Mix(Vector4.UnitW));
        x = unchecked(x * 31 + Mix(Vector4.UnitX));
        x = unchecked(x * 31 + Mix(Vector4.UnitY));
        x = unchecked(x * 31 + Mix(Vector4.UnitZ));
        return x;
    }

    public static int Vector4Group16(int x)
    {
        x = unchecked(x * 31 + Mix(Vector4.Zero));
        return x;
    }

    public static int Vector4Special(int x)
    {
        var v = new Vector4(float.NaN);
        var w = Vector4.NaN;
        int mask = Mix(Vector4.IsNaN(v)) ^ Mix(Vector4.IsNegative(Vector4.NegativeZero));
        return mask + (v.Equals(w) ? 1 : 0) + (v == w ? 2 : 0) + (v.Equals((object)w) ? 4 : 0);
    }

    public static int Vector2Index(int x)
    {
        var a = new Vector2(x & 15);
        var copy = a;
        try
        {
            a[x] = -3.5f;
            return Mix(a) ^ Mix(copy);
        }
        catch (ArgumentOutOfRangeException)
        {
            return Mix(a) + 1;
        }
    }

    public static int Vector2Read(int x)
    {
        var a = new Vector2(x & 15);
        try { return BitConverter.SingleToInt32Bits(a[x]); }
        catch (ArgumentOutOfRangeException) { return Mix(a) + 2; }
    }

    public static int Vector2Format(int x)
    {
        var a = new Vector2((x & 7) + 0.5f);
        var b = Vector2.Create((x & 7) + 0.5f);
        string text = a.ToString();
        int hash = a.GetHashCode() == b.GetHashCode() ? 1 : 0;
        for (int i = 0; i < text.Length; ++i) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int Vector3Index(int x)
    {
        var a = new Vector3(x & 15);
        var copy = a;
        try
        {
            a[x] = -3.5f;
            return Mix(a) ^ Mix(copy);
        }
        catch (ArgumentOutOfRangeException)
        {
            return Mix(a) + 1;
        }
    }

    public static int Vector3Read(int x)
    {
        var a = new Vector3(x & 15);
        try { return BitConverter.SingleToInt32Bits(a[x]); }
        catch (ArgumentOutOfRangeException) { return Mix(a) + 2; }
    }

    public static int Vector3Format(int x)
    {
        var a = new Vector3((x & 7) + 0.5f);
        var b = Vector3.Create((x & 7) + 0.5f);
        string text = a.ToString();
        int hash = a.GetHashCode() == b.GetHashCode() ? 1 : 0;
        for (int i = 0; i < text.Length; ++i) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int Vector4Index(int x)
    {
        var a = new Vector4(x & 15);
        var copy = a;
        try
        {
            a[x] = -3.5f;
            return Mix(a) ^ Mix(copy);
        }
        catch (ArgumentOutOfRangeException)
        {
            return Mix(a) + 1;
        }
    }

    public static int Vector4Read(int x)
    {
        var a = new Vector4(x & 15);
        try { return BitConverter.SingleToInt32Bits(a[x]); }
        catch (ArgumentOutOfRangeException) { return Mix(a) + 2; }
    }

    public static int Vector4Format(int x)
    {
        var a = new Vector4((x & 7) + 0.5f);
        var b = Vector4.Create((x & 7) + 0.5f);
        string text = a.ToString();
        int hash = a.GetHashCode() == b.GetHashCode() ? 1 : 0;
        for (int i = 0; i < text.Length; ++i) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }
}
