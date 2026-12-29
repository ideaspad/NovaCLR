using System;
using System.Numerics;
using System.Globalization;

public static class NumericWide32Cases
{
    private static int Score(string s)
    {
        int value = s.Length;
        for (int i = 0; i < s.Length; i++) value = unchecked(value * 31 + s[i]);
        return value;
    }

    public static int SignedBigMul(int x)
    {
        Int128 a = -(Int128.One << 110) + x;
        Int128 b = (Int128.One << 75) + (uint)(x % 11);
        Int128 high = Int128.BigMul(a, b, out Int128 low);
        return Score(high.ToString()) + 5 * Score(low.ToString());
    }

    public static int SignedPair(int x)
    {
        Int128 a = -(Int128.One << 110) + x;
        Int128 b = (Int128.One << 65) + (uint)(x % 13);
        var result = Int128.DivRem(a, b);
        var q = result.Quotient;
        var r = result.Remainder;
        return Score(q.ToString()) + Score(r.ToString()) * 13;
    }

    public static int SignedBoxes(int x)
    {
        Int128 a = -(Int128.One << 110) + x;
        object boxed = a;
        Int128 b = (Int128)boxed;
        return (a.Equals(boxed) ? 1 : 0) + (a.Equals((object)x) ? 2 : 0) +
            (a.GetHashCode() == b.GetHashCode() ? 4 : 0) + b.CompareTo(boxed) * 7 + b.CompareTo(null) * 11;
    }

    public static int SignedText(int x)
    {
        Int128 a = x == 0 ? Int128.MinValue : x == 1 ? Int128.MaxValue : -(Int128.One << 110) + x;
        return Score(a.ToString()) + 3 * Score(a.ToString((IFormatProvider)null)) +
            5 * Score(a.ToString("D44")) + 7 * Score(a.ToString("X", null));
    }

    public static int SignedFormat(int x)
    {
        Int128 a = x == 0 ? Int128.MinValue : x == 1 ? Int128.MaxValue : -(Int128.One << 110) + x;
        Span<byte> bytes = new byte[x == -1 ? 1 : 140];
        Span<char> chars = new char[x == -1 ? 1 : 140];
        ReadOnlySpan<char> fmt = x > 0 ? "B".AsSpan() : "X".AsSpan();
        bool byteOk = a.TryFormat(bytes, out int n, fmt, null);
        bool charOk = a.TryFormat(chars, out int m, fmt, null);
        int sum = (byteOk ? 1 : 0) + (charOk ? 2 : 0) + n * 3 + m * 5;
        for (int i = 0; i < n; i++) sum = sum * 7 + bytes[i];
        for (int i = 0; i < m; i++) sum = sum * 11 + chars[i];
        return sum;
    }

    public static int SignedParse(int x)
    {
        string s = x < 0 ? " -1234567890123456789098765432101234567 " : "+0023456789012345678901234567890";
        ReadOnlySpan<char> chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 32, 52, 48, 57, 54, 32 };
        const NumberStyles style = NumberStyles.Integer;
        return Score(Int128.Parse(s).ToString()) + Score(Int128.Parse(s, null).ToString()) * 3 +
            Score(Int128.Parse(s, style).ToString()) * 5 + Score(Int128.Parse(s, style, null).ToString()) * 7 +
            Score(Int128.Parse(chars, null).ToString()) * 11 + Score(Int128.Parse(chars, style, null).ToString()) * 13 +
            (int)Int128.Parse(bytes, null) * 17 + (int)Int128.Parse(bytes, style, null) * 19;
    }

    public static int SignedAttempts(int x)
    {
        string s = x < 0 ? "-12" : x == 0 ? "1BAD" :
            x == 1 ? "00045" : "340282366920938463463374607431768211456";
        ReadOnlySpan<char> chars = s.AsSpan();
        byte[] data = new byte[] { 49, 50, 51 };
        if (x == 0) data[1] = 255;
        ReadOnlySpan<byte> bytes = data;
        const NumberStyles style = NumberStyles.HexNumber;
        int ok = Int128.TryParse(s, out Int128 a) ? 1 : 0;
        ok += Int128.TryParse(s, null, out Int128 b) ? 2 : 0;
        ok += Int128.TryParse(s, style, null, out Int128 c) ? 4 : 0;
        ok += Int128.TryParse(chars, out Int128 d) ? 8 : 0;
        ok += Int128.TryParse(chars, null, out Int128 e) ? 16 : 0;
        ok += Int128.TryParse(chars, style, null, out Int128 f) ? 32 : 0;
        ok += Int128.TryParse(bytes, out Int128 g) ? 64 : 0;
        ok += Int128.TryParse(bytes, null, out Int128 h) ? 128 : 0;
        ok += Int128.TryParse(bytes, style, null, out Int128 i) ? 256 : 0;
        return ok + (int)(a + b + c + d + e + f + g + h + i) * 521;
    }

    public static int SignedFailure(int x)
    {
        try
        {
            string s = x == 1 ? null : x < 0 ? "1" + "23a" : "340282366920938463463374607431768211456";
            return (int)Int128.Parse(s);
        }
        catch (ArgumentNullException) { return 7; }
        catch (FormatException) { return 11; }
        catch (OverflowException) { return 13; }
    }

    public static int UnsignedBigMul(int x)
    {
        UInt128 a = (UInt128.One << 120) + (uint)x;
        UInt128 b = (UInt128.One << 75) + (uint)(x % 11);
        UInt128 high = UInt128.BigMul(a, b, out UInt128 low);
        return Score(high.ToString()) + 5 * Score(low.ToString());
    }

    public static int UnsignedPair(int x)
    {
        UInt128 a = (UInt128.One << 120) + (uint)x;
        UInt128 b = (UInt128.One << 65) + (uint)(x % 13);
        var result = UInt128.DivRem(a, b);
        var q = result.Quotient;
        var r = result.Remainder;
        return Score(q.ToString()) + Score(r.ToString()) * 13;
    }

    public static int UnsignedBoxes(int x)
    {
        UInt128 a = (UInt128.One << 120) + (uint)x;
        object boxed = a;
        UInt128 b = (UInt128)boxed;
        return (a.Equals(boxed) ? 1 : 0) + (a.Equals((object)x) ? 2 : 0) +
            (a.GetHashCode() == b.GetHashCode() ? 4 : 0) + b.CompareTo(boxed) * 7 + b.CompareTo(null) * 11;
    }

    public static int UnsignedText(int x)
    {
        UInt128 a = x == 0 ? UInt128.MinValue : x == 1 ? UInt128.MaxValue : (UInt128.One << 120) + (uint)x;
        return Score(a.ToString()) + 3 * Score(a.ToString((IFormatProvider)null)) +
            5 * Score(a.ToString("D44")) + 7 * Score(a.ToString("X", null));
    }

    public static int UnsignedFormat(int x)
    {
        UInt128 a = x == 0 ? UInt128.MinValue : x == 1 ? UInt128.MaxValue : (UInt128.One << 120) + (uint)x;
        Span<byte> bytes = new byte[x == -1 ? 1 : 140];
        Span<char> chars = new char[x == -1 ? 1 : 140];
        ReadOnlySpan<char> fmt = x > 0 ? "B".AsSpan() : "X".AsSpan();
        bool byteOk = a.TryFormat(bytes, out int n, fmt, null);
        bool charOk = a.TryFormat(chars, out int m, fmt, null);
        int sum = (byteOk ? 1 : 0) + (charOk ? 2 : 0) + n * 3 + m * 5;
        for (int i = 0; i < n; i++) sum = sum * 7 + bytes[i];
        for (int i = 0; i < m; i++) sum = sum * 11 + chars[i];
        return sum;
    }

    public static int UnsignedParse(int x)
    {
        string s = x < 0 ? " 1234567890123456789098765432101234567 " : "+0023456789012345678901234567890";
        ReadOnlySpan<char> chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 32, 52, 48, 57, 54, 32 };
        const NumberStyles style = NumberStyles.Integer;
        return Score(UInt128.Parse(s).ToString()) + Score(UInt128.Parse(s, null).ToString()) * 3 +
            Score(UInt128.Parse(s, style).ToString()) * 5 + Score(UInt128.Parse(s, style, null).ToString()) * 7 +
            Score(UInt128.Parse(chars, null).ToString()) * 11 + Score(UInt128.Parse(chars, style, null).ToString()) * 13 +
            (int)UInt128.Parse(bytes, null) * 17 + (int)UInt128.Parse(bytes, style, null) * 19;
    }

    public static int UnsignedAttempts(int x)
    {
        string s = x < 0 ? "-12" : x == 0 ? "1BAD" :
            x == 1 ? "00045" : "340282366920938463463374607431768211456";
        ReadOnlySpan<char> chars = s.AsSpan();
        byte[] data = new byte[] { 49, 50, 51 };
        if (x == 0) data[1] = 255;
        ReadOnlySpan<byte> bytes = data;
        const NumberStyles style = NumberStyles.HexNumber;
        int ok = UInt128.TryParse(s, out UInt128 a) ? 1 : 0;
        ok += UInt128.TryParse(s, null, out UInt128 b) ? 2 : 0;
        ok += UInt128.TryParse(s, style, null, out UInt128 c) ? 4 : 0;
        ok += UInt128.TryParse(chars, out UInt128 d) ? 8 : 0;
        ok += UInt128.TryParse(chars, null, out UInt128 e) ? 16 : 0;
        ok += UInt128.TryParse(chars, style, null, out UInt128 f) ? 32 : 0;
        ok += UInt128.TryParse(bytes, out UInt128 g) ? 64 : 0;
        ok += UInt128.TryParse(bytes, null, out UInt128 h) ? 128 : 0;
        ok += UInt128.TryParse(bytes, style, null, out UInt128 i) ? 256 : 0;
        return ok + (int)(a + b + c + d + e + f + g + h + i) * 521;
    }

    public static int UnsignedFailure(int x)
    {
        try
        {
            string s = x == 1 ? null : x < 0 ? "1" + "23a" : "340282366920938463463374607431768211456";
            return (int)UInt128.Parse(s);
        }
        catch (ArgumentNullException) { return 7; }
        catch (FormatException) { return 11; }
        catch (OverflowException) { return 13; }
    }

    private static T Arithmetic<T>(T a, T b) where T : IBinaryInteger<T>
    {
        T value = +a + b * (a - T.One);
        T next = ++value;
        T prior = --value;
        return -next + prior * (a / b) + a % b;
    }

    public static int GenericArithmetic(int x) => Arithmetic(x, 13);

    private static T Checked<T>(T x, T y, int step) where T : INumber<T>
    {
        checked
        {
            if (step == 1) return x + y;
            if (step == 2) return x - y;
            if (step == 3) return x * y;
            if (step == 4) return x / y;
            if (step == 5) return ++x;
            if (step == 6) return --x;
            return -x;
        }
    }

    public static int GenericChecked(int x)
    {
        int sum = 0;
        for (int i = 1; i <= 7; i++)
        {
            try { sum = sum * 13 + Checked(x, i == 4 ? -1 : 7, i); }
            catch (OverflowException) { sum = sum * 13 + i; }
        }
        return sum;
    }

    private static int Relations<T>(T a, T b) where T : INumber<T> =>
        (a > b ? 1 : 0) + (a < b ? 2 : 0) + (a <= b ? 4 : 0) + (a >= b ? 8 : 0) +
        (a == b ? 16 : 0) + (a != b ? 32 : 0);

    public static int GenericRelations(int x) => Relations(x, -1) + 99 * Relations(1, x);

    private static T Shift<T>(T value, int n) where T : IBinaryInteger<T> =>
        (value << n) ^ ((value >> n) | (~value & (value >>> n))) ^ T.AllBitsSet;

    public static int GenericShift(int x) => Shift(x, 35) + 17 * Shift(~x, x);

    private static T Bits<T>(T value, int n) where T : IBinaryInteger<T>
    {
        T leading = T.LeadingZeroCount(value);
        T trailing = T.TrailingZeroCount(value);
        T count = T.PopCount(value);
        T pow = T.IsPow2(value) ? T.One : T.Zero;
        T log = T.Log2(value & (T.AllBitsSet >>> 1));
        return leading + (trailing << 6) + (count << 12) + (log << 18) + (pow << 26)
            + T.RotateLeft(value, n) - T.RotateRight(value, n);
    }

    public static int GenericBits(int x) => Bits(x, -7) + 17 * Bits(~x, x);

    private static T Identity<T>(T value) where T : INumber<T>, ISignedNumber<T>, IMinMaxValue<T> =>
        value * T.MultiplicativeIdentity + T.AdditiveIdentity - T.NegativeOne +
        T.MaxValue * value - T.MinValue;

    public static int GenericIdentity(int x) => Identity(x);

    private static int Classify<T>(T value) where T : INumberBase<T> =>
        T.Radix + (T.IsCanonical(value) ? 4 : 0) + (T.IsComplexNumber(value) ? 8 : 0) +
        (T.IsEvenInteger(value) ? 16 : 0) + (T.IsFinite(value) ? 32 : 0) +
        (T.IsImaginaryNumber(value) ? 64 : 0) + (T.IsInfinity(value) ? 128 : 0) +
        (T.IsInteger(value) ? 256 : 0) + (T.IsNaN(value) ? 512 : 0) +
        (T.IsNegative(value) ? 1024 : 0) + (T.IsNegativeInfinity(value) ? 2048 : 0) +
        (T.IsNormal(value) ? 4096 : 0) + (T.IsOddInteger(value) ? 8192 : 0) +
        (T.IsPositive(value) ? 16384 : 0) + (T.IsPositiveInfinity(value) ? 32768 : 0) +
        (T.IsRealNumber(value) ? 65536 : 0) + (T.IsSubnormal(value) ? 131072 : 0) +
        (T.IsZero(value) ? 262144 : 0);

    public static int GenericClassify(int x) => Classify(x);

    private static T Range<T>(T x, T y, T z) where T : INumber<T> =>
        T.Clamp(x, y, z) + T.ClampNative(x, y, z) * T.Min(x, y) +
        T.Max(x, z) + T.MaxNative(x, y) * T.MinNative(x, z) -
        T.MaxNumber(x, y) * T.MinNumber(x, z) + T.MultiplyAddEstimate(x, y, z);

    public static int GenericRange(int x) => Range(x, -1, 7);

    private static T Magnitude<T>(T a, T b) where T : INumber<T> =>
        T.MaxMagnitude(a, b) + T.MinMagnitudeNumber(a, b) * b +
        T.MaxMagnitudeNumber(a, b) * a + T.MinMagnitude(a, b);

    public static int GenericMagnitude(int x) => Magnitude(x, 1) + Magnitude(-1, x) * 11;

    private static T Positive<T>(T value, T sign) where T : INumber<T> =>
        T.CopySign(value, sign) + T.Abs(value) + (T.Sign(value) < 0 ? T.One : T.Zero);

    public static int GenericPositive(int x)
    {
        try { return Positive(x, -1); }
        catch (OverflowException) { return 41; }
    }

    public static int SignedPairAddress(int x)
    {
        Int128 a = (Int128.One << 117) + (uint)x;
        var result = Int128.DivRem(a, (Int128.One << 63) + 1u);
        return Score(result.Quotient.ToString()) + 11 * Score(result.Remainder.ToString("X"));
    }

    public static int UnsignedPairAddress(int x)
    {
        UInt128 a = (UInt128.One << 117) + (uint)x;
        var result = UInt128.DivRem(a, (UInt128.One << 63) + 1u);
        return Score(result.Quotient.ToString()) + 11 * Score(result.Remainder.ToString("X"));
    }

    public static int WideStyled(int x)
    {
        string s = x == 0 ? "(123,400.00)" : x == 1 ? "+1.20e5" : x == -1 ? "\u00a4 123.00" :
            x < 0 ? "123,000.0-" : "  1E38 ";
        const NumberStyles any = NumberStyles.Any;
        Int128 a = Int128.Parse(s, any);
        bool valid = UInt128.TryParse(s, any, null, out UInt128 b);
        return Score(a.ToString()) + Score(b.ToString()) * 123 + (valid ? 1 : 0);
    }

    public static int WideStyledFailure(int x)
    {
        string s = x == 0 ? "1.25" : x == 1 ? "1e90000" : x == -1 ? "42.00!" :
            x < 0 ? "123E-5" : "1.00";
        try
        {
            var style = x == int.MaxValue ? NumberStyles.AllowHexSpecifier | NumberStyles.AllowLeadingSign :
                NumberStyles.Float;
            return (int)Int128.Parse(s, style);
        }
        catch (FormatException) { return 3; }
        catch (OverflowException) { return 5; }
        catch (ArgumentException) { return 11; }
    }

    private static T Parse<T>(string s) where T : INumberBase<T>
    {
        ReadOnlySpan<char> chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 52, 50, 48 };
        const NumberStyles style = NumberStyles.Number;
        return T.Parse(s, style, null) + T.Parse(chars, style, null) - T.Parse(bytes, style, null);
    }

    public static int GenericParse(int x) => Parse<int>(x < 0 ? "-1,234" : "34.00");

    private static T Try<T>(string s) where T : INumberBase<T>
    {
        ReadOnlySpan<char> chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 32, 48, 49, 50 };
        const NumberStyles style = NumberStyles.HexNumber;
        T score = T.TryParse(s, style, null, out T a) ? T.One : T.Zero;
        if (T.TryParse(chars, style, null, out T b)) score++;
        if (T.TryParse(bytes, style, null, out T c)) score++;
        return score + a - b * c;
    }

    public static int GenericTry(int x) => Try<int>(x == 0 ? null : x == 1 ? "BAD" :
        x < 0 ? "FFFFFFFF" : "100000000");

    private static T Read<T>(byte[] data, bool unsigned) where T : IBinaryInteger<T>
    {
        ReadOnlySpan<byte> span = data;
        T result = T.ReadLittleEndian(data, unsigned) + T.ReadBigEndian(data, unsigned);
        result += T.ReadLittleEndian(data, 1, unsigned) + T.ReadBigEndian(data, 1, unsigned);
        result += T.ReadLittleEndian(span, unsigned) + T.ReadBigEndian(span, unsigned);
        if (T.TryReadLittleEndian(span, unsigned, out T a)) result += a;
        if (T.TryReadBigEndian(span, unsigned, out T b)) result += b;
        return result;
    }

    public static int GenericRead(int x)
    {
        byte[] data = new byte[] { 255, 128, 128, 210 };
        if (x >= 0) data[0] = 4;
        try { return Read<int>(data, x == 0); }
        catch (OverflowException) { return 7; }
    }

    private static T TryWide<T>(byte[] bytes, bool unsigned) where T : IBinaryInteger<T>
    {
        ReadOnlySpan<byte> data = bytes;
        T result = T.TryReadLittleEndian(data, unsigned, out T a) ? T.One : T.Zero;
        if (T.TryReadBigEndian(data, unsigned, out T b)) result++;
        return result + a + b;
    }

    public static int GenericTryWide(int x)
    {
        byte[] bytes = new byte[] { 255, 255, 128, 2, 4, 0 };
        if (x <= 0) bytes[5] = 255;
        return TryWide<int>(bytes, x >= 0);
    }

    private static int Width<T>(T value) where T : IBinaryInteger<T> =>
        value.GetByteCount() * 137 + value.GetShortestBitLength();

    public static int GenericWidth(int x) => Width(x);

    private static int Write<T>(T value) where T : IBinaryInteger<T>
    {
        byte[] data = new byte[12];
        Span<byte> span = data.AsSpan(8, 4);
        int n = value.WriteBigEndian(data) + value.WriteLittleEndian(data, 4) +
            value.WriteBigEndian(span);
        for (int i = 0; i < data.Length; i++) n = n * 7 + data[i];
        n += value.WriteLittleEndian(data) + value.WriteBigEndian(data, 4) +
            value.WriteLittleEndian(span);
        for (int i = 0; i < data.Length; i++) n = n * 13 + data[i];
        return n;
    }

    public static int GenericWrite(int x) => Write(x);

    private static int ProbeWrite<T>(T number, int length) where T : IBinaryInteger<T>
    {
        byte[] bytes = new byte[length];
        Span<byte> span = bytes;
        int n = number.TryWriteBigEndian(span, out int first) ? 1 : 0;
        for (int i = 0; i < span.Length; ++i) n = n * 31 + span[i];
        if (number.TryWriteLittleEndian(span, out int second)) n += 4;
        for (int i = 0; i < span.Length; ++i) n = n * 17 + span[i];
        return n + first * 13 + second * 17;
    }

    public static int GenericProbeWrite(int x) => ProbeWrite(x, x == 1 || x < 0 ? 5 : 3);

    private static T FromLong<T>(long input, int mode) where T : INumberBase<T>
    {
        if (mode == 1) return T.CreateChecked(input);
        if (mode == 2) return T.CreateSaturating(input);
        return T.CreateTruncating(input);
    }

    public static int GenericConvert(int x)
    {
        long n = x * 17L + 11;
        int sum = FromLong<int>(n, 2) + 7 * FromLong<int>(n, 3);
        try { return sum + 13 * FromLong<int>(n, 1); }
        catch (OverflowException) { return sum + 999; }
    }

    private static T Quotient<T>(T a, T b) where T : IBinaryInteger<T>
    {
        var result = T.DivRem(a, b);
        return result.Quotient - result.Remainder;
    }

    public static int GenericQuotient(int x)
    {
        int score = Quotient(x, -17);
        try { return score * 13 + Quotient(int.MinValue, x); }
        catch (DivideByZeroException) { return score + 41; }
        catch (OverflowException) { return score + 67; }
    }

    private static T Compare<T>(T left, T right) where T : IComparisonOperators<T, T, bool> =>
        left < right ? left : right;

    public static int GenericComparisonConstraint(int x) => Compare(x, 17);
}
