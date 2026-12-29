using System;
using System.Globalization;
using System.Numerics;

public static class Complex32Cases
{
    // Compare bounded projections of transcendental results. Signed zeros and
    // special values have separate probes which observe the actual IEEE sign.
    private static int Part(double d)
    {
        if (double.IsNaN(d)) return 113;
        if (double.IsPositiveInfinity(d)) return 127;
        if (double.IsNegativeInfinity(d)) return -127;
        if (d == 0) return double.IsNegative(d) ? -3 : 3;
        if (d > 100000 || d < -100000) return d < 0 ? -389 : 389;
        return (int)Math.Round(d * 1000);
    }

    private static int Pair(Complex z)
    {
        return unchecked(Part(z.Real) * 257 + Part(z.Imaginary));
    }

    private static int Text(string text)
    {
        int sum = 0;
        for (int i = 0; i < text.Length; i++) sum = unchecked(sum * 37 + text[i]);
        return sum;
    }

    public static int Properties(int x)
    {
        Complex z = new Complex(x, 4);
        Complex zero = default;
        return Pair(z) + Pair(zero) + Part(z.Magnitude) * 7 + Part(z.Phase) * 11 + Part(Complex.Abs(z));
    }

    public static int Constants(int x)
    {
        Complex z = x > 0 ? Complex.One : Complex.Zero;
        return Pair(z) + Pair(Complex.ImaginaryOne) + Pair(Complex.NaN) * 3 +
            Pair(Complex.Infinity) * 7 + Part(Complex.One.Real);
    }

    public static int Compare(int x)
    {
        Complex a = new Complex(x == 0 ? double.NaN : x, -0d);
        Complex b = new Complex(a.Real, 0d);
        return (a == b ? 1 : 0) + (a != b ? 2 : 0) + (a.Equals(b) ? 4 : 0) +
            (a.Equals((object)null) ? 8 : 0) + (a.GetHashCode() == b.GetHashCode() ? 16 : 0);
    }

    public static int Unary(int x)
    {
        Complex z = new Complex(x % 7, -3.5);
        int a = Pair(+z) + 3 * Pair(-z) + 5 * Pair(Complex.Negate(z)) + 7 * Pair(Complex.Conjugate(z));
        int b = Pair(z++) + 11 * Pair(z) + 13 * Pair(--z);
        return a ^ b ^ Pair(Complex.Reciprocal(z)) ^ Pair(Complex.Reciprocal(Complex.Zero));
    }

    public static int Classify(int x)
    {
        Complex a = x == 0 ? Complex.Zero : x == 1 ? Complex.ImaginaryOne :
            x == -1 ? new Complex(-1, 2) : x > 0 ? new Complex(double.NaN, double.PositiveInfinity) :
            new Complex(double.Epsilon, -0.0);
        return (Complex.IsComplexNumber(a) ? 1 : 0) + (Complex.IsImaginaryNumber(a) ? 2 : 0) +
            (Complex.IsRealNumber(a) ? 4 : 0) + (Complex.IsNaN(a) ? 8 : 0) + (Complex.IsFinite(a) ? 16 : 0) +
            (Complex.IsInfinity(a) ? 32 : 0) + (Complex.IsNormal(a) ? 64 : 0) +
            (Complex.IsSubnormal(a) ? 128 : 0);
    }

    public static int ClassifyReal(int x)
    {
        Complex a = new Complex(x == 0 ? -0d : x == 1 ? double.PositiveInfinity :
            x == -1 ? double.NegativeInfinity : x, 0);
        return (Complex.IsPositive(a) ? 1 : 0) + (Complex.IsNegative(a) ? 2 : 0) +
            (Complex.IsInteger(a) ? 4 : 0) + (Complex.IsEvenInteger(a) ? 8 : 0) +
            (Complex.IsOddInteger(a) ? 16 : 0) + (Complex.IsPositiveInfinity(a) ? 32 : 0) +
            (Complex.IsNegativeInfinity(a) ? 64 : 0);
    }

    public static int AddMixed(int x)
    {
        Complex a = new Complex(x % 7, 3);
        Complex b = new Complex(2, -1);
        double k = (x % 5) * 0.5;
        return Pair(a + b) + Pair(k + b) * 3 + Pair(a + k) * 5 +
            Pair(Complex.Add(a, b)) * 7 + Pair(Complex.Add(k, b)) * 11 +
            Pair(Complex.Add(a, k)) * 13;
    }

    public static int SubtractMixed(int x)
    {
        Complex a = new Complex(x % 7, 3);
        Complex b = new Complex(2, -1);
        double k = (x % 5) * 0.5;
        return Pair(a - b) + Pair(k - b) * 3 + Pair(a - k) * 5 +
            Pair(Complex.Subtract(a, b)) * 7 + Pair(Complex.Subtract(k, b)) * 11 +
            Pair(Complex.Subtract(a, k)) * 13;
    }

    public static int MultiplyMixed(int x)
    {
        Complex a = new Complex(x % 7, 3);
        Complex b = new Complex(2, -1);
        double k = (x % 5) * 0.5;
        return Pair(a * b) + Pair(k * b) * 3 + Pair(a * k) * 5 +
            Pair(Complex.Multiply(a, b)) * 7 + Pair(Complex.Multiply(k, b)) * 11 +
            Pair(Complex.Multiply(a, k)) * 13;
    }

    public static int DivideMixed(int x)
    {
        Complex a = new Complex(x % 7, 3);
        Complex b = new Complex(2, -1);
        double k = (x % 5) * 0.5;
        return Pair(a / b) + Pair(k / b) * 3 + Pair(a / k) * 5 +
            Pair(Complex.Divide(a, b)) * 7 + Pair(Complex.Divide(k, b)) * 11 +
            Pair(Complex.Divide(a, k)) * 13;
    }

    public static int RatioBounds(int x)
    {
        Complex a = new Complex(x == 0 ? 0 : x > 0 ? double.PositiveInfinity : 5,
            x == -1 ? double.NegativeInfinity : 1);
        Complex b = new Complex(x % 3, x % 5);
        return Pair(a * 2d) + Pair(a / 2d) * 3 + Pair(a / b) * 7 + Pair(1d / b) * 11;
    }

    public static int Extremes(int x)
    {
        Complex a = new Complex(3, 4);
        Complex b = new Complex(x == 0 ? double.NaN : x, -5);
        return Pair(Complex.MaxMagnitude(a, b)) + 3 * Pair(Complex.MinMagnitude(a, b)) +
            5 * Pair(Complex.MaxMagnitude(a, -a));
    }

    public static int Roots(int x)
    {
        Complex z = new Complex(x % 7, x > 0 ? -0d : 3.0);
        return Pair(Complex.Sqrt(z)) ^ Pair(Complex.Pow(z, 1.25)) ^ Pair(Complex.Pow(z, new Complex(0.5, -1)));
    }

    public static int Logs(int x)
    {
        Complex z = new Complex(x % 7, 0.5);
        return Pair(Complex.Log(z)) + Pair(Complex.Log10(z)) * 3 + Pair(Complex.Log(z, 3)) * 7 +
            Pair(Complex.Exp(z)) * 11 + Pair(Complex.FromPolarCoordinates(3, z.Real)) * 13;
    }

    public static int Trig(int x)
    {
        Complex z = new Complex((x % 11) * 0.125 + 0.25, -0.375);
        return Pair(Complex.Sin(z)) + Pair(Complex.Cos(z)) * 3 + Pair(Complex.Tan(z)) * 7 +
            Pair(Complex.Sinh(z)) * 11 + Pair(Complex.Cosh(z)) * 13 + Pair(Complex.Tanh(z)) * 17;
    }

    public static int InverseTrig(int x)
    {
        Complex z = new Complex((x % 11) * 0.125 + 0.25, 0.375);
        return Pair(Complex.Asin(z)) + Pair(Complex.Acos(z)) * 3 + Pair(Complex.Atan(z)) * 5;
    }

    public static int Casts(int x)
    {
        return Pair((byte)x) + Pair((sbyte)x) * 3 + Pair((char)x) * 5 + Pair((short)x) * 7 +
            Pair((ushort)x) * 11 + Pair(x) * 13 + Pair((uint)x) * 17 + Pair((long)x) * 19 +
            Pair((ulong)x) * 23 + Pair((double)x) * 29 + Pair((float)x) * 31 + Pair((Half)x) * 37 +
            Pair((nint)x) * 41 + Pair((nuint)x) * 43;
    }

    public static int DecimalCast(int x)
    {
        return Pair((Complex)(decimal)x) + Pair((Complex)(Int128)x) * 5 + Pair((Complex)(UInt128)x) * 7;
    }

    public static int Generic(int x)
    {
        return Pair(Complex.CreateChecked(x)) ^ Pair(Complex.CreateSaturating((double)x)) ^
            Pair(Complex.CreateTruncating((long)x));
    }

    public static int Printed(int x)
    {
        Complex z = new Complex(x, -3.125);
        return Text(z.ToString()) + 3 * Text(z.ToString((IFormatProvider)null)) +
            5 * Text(z.ToString("F2")) + 7 * Text(z.ToString("G3", null));
    }

    public static int Span(int x)
    {
        Complex z = new Complex(x, -3.125);
        Span<char> chars = new char[x == 1 ? 2 : 48];
        Span<byte> bytes = new byte[x == -1 ? 1 : 48];
        ReadOnlySpan<char> fmt = "F2".AsSpan();
        bool a = z.TryFormat(chars, out int n, fmt, null);
        bool b = z.TryFormat(bytes, out int m, fmt, null);
        int sum = (a ? n : -n) + 7 * (b ? m : -m);
        for (int i = 0; i < n; ++i) sum = sum * 37 + chars[i];
        for (int i = 0; i < m; ++i) sum = sum * 41 + bytes[i];
        return sum;
    }

    public static int Parsed(int x)
    {
        string text = x < 0 ? "<1.5; -3>" : "<-3;1.2e1>";
        ReadOnlySpan<char> span = text.AsSpan();
        return Pair(Complex.Parse(text, null)) + 3 * Pair(Complex.Parse(span, null)) +
            5 * Pair(Complex.Parse(text, NumberStyles.Float, null)) +
            7 * Pair(Complex.Parse(span, NumberStyles.Float, null));
    }

    public static int Tried(int x)
    {
        string text = x == 0 ? "<1,000; 2>" : x == 1 ? "1;2" : x == -1 ? "<5; -3>" : x < 0 ? null : "<0;0>";
        ReadOnlySpan<char> span = text.AsSpan();
        bool ok = Complex.TryParse(text, null, out Complex a);
        bool ok2 = Complex.TryParse(text, NumberStyles.Float, null, out Complex b);
        bool ok3 = Complex.TryParse(span, null, out Complex c);
        bool ok4 = Complex.TryParse(span, NumberStyles.Float, null, out Complex d);
        return Pair(a) + Pair(b) * 3 + Pair(c) * 5 + Pair(d) * 7 +
            (ok ? 1 : 0) + (ok2 ? 2 : 0) + (ok3 ? 4 : 0) + (ok4 ? 8 : 0);
    }

    public static int Box(int x)
    {
        Complex z = new Complex(x == 0 ? double.NaN : x, -0.0);
        object boxed = z;
        Complex copy = (Complex)boxed;
        Complex equivalent = new Complex(z.Real, 0);
        return Pair(copy) + (z.Equals(boxed) ? 1 : 0) + (equivalent.Equals(boxed) ? 2 : 0) +
            (z.Equals((object)x) ? 4 : 0) + (boxed is Complex ? 8 : 0);
    }

    public static int BranchCuts(int x)
    {
        Complex z = new Complex(x < 0 ? -2 : x == 0 ? 0 : 2, -0d);
        return Pair(Complex.Asin(z)) + Pair(Complex.Acos(z)) * 7 +
            Pair(Complex.Atan(z)) * 11 + Pair(Complex.Sqrt(z)) * 13;
    }

    public static int EqualMagnitude(int x)
    {
        Complex a = new Complex(3, 4);
        Complex b = new Complex(x == 0 ? 0 : x > 0 ? -3 : 3, x == 0 ? 5 : -4);
        return Pair(Complex.MaxMagnitude(a, b)) + Pair(Complex.MinMagnitude(a, b)) * 3 +
            Pair(Complex.MaxMagnitude(b, a)) * 7 + Pair(Complex.MinMagnitude(b, a)) * 11;
    }

    public static int InvalidParse(int x)
    {
        try
        {
            string text = x < 0 ? null : x == 0 ? "2, 4" : "<1;NotANumber>";
            return Pair(Complex.Parse(text, null));
        }
        catch (ArgumentNullException) { return 27; }
        catch (FormatException) { return 29; }
        catch (OverflowException) { return 31; }
    }
}
