using System;
using System.Numerics;

public static class BigIntegerCases
{
    private static int TextHash(string s)
    {
        int h = s.Length;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 131 + s[i]);
        return h;
    }

    private static int BytesHash(BigInteger v)
    {
        byte[] b = v.ToByteArray();
        int h = unchecked(b.Length * 17 ^ v.Sign);
        for (int i = 0; i < b.Length; i++) h = unchecked(h * 131 + b[i]);
        return h;
    }

    // CoreLib HashCode and Numerics must share the same s_seed field in both paths.
    public static int SharedHashCode(int x)
    {
        byte[] words = [(byte)x, (byte)(x >> 8), (byte)(x >> 16), (byte)(x >> 24), 1, 2, 3, 4];
        HashCode direct = default;
        direct.AddBytes(words);
        direct.Add(1);
        int hash = direct.ToHashCode();
        BigInteger value = new BigInteger(words);
        return hash == value.GetHashCode() ? 1 : 0;
    }

    // 1. Constructors (int, uint, long, ulong, byte[], ReadOnlySpan<byte> unsigned & bigEndian, stackalloc) + constants
    public static int ConstructorsAndConstants(int x)
    {
        BigInteger c0 = BigInteger.Zero;
        BigInteger c1 = BigInteger.One;
        BigInteger cm1 = BigInteger.MinusOne;
        BigInteger bi = new BigInteger(x);
        BigInteger bu = new BigInteger(unchecked((uint)x));
        BigInteger bl = new BigInteger((long)x * 0x100000003L - 17L);
        BigInteger bq = new BigInteger(unchecked((ulong)(uint)x << 33) | 0xDEADBEEFUL);
        BigInteger imp = (BigInteger)(short)x + (BigInteger)(sbyte)x + (BigInteger)(byte)x + (BigInteger)(ushort)x;

        byte[] raw = [0x80, 0x00, 0x00, 0x00, (byte)(x & 0xFF), 0x7F];
        BigInteger fromArr = new BigInteger(raw);
        BigInteger fromSpanSignedLE = new BigInteger((ReadOnlySpan<byte>)raw, isUnsigned: false, isBigEndian: false);
        BigInteger fromSpanUnsignedLE = new BigInteger((ReadOnlySpan<byte>)raw, isUnsigned: true, isBigEndian: false);
        BigInteger fromSpanSignedBE = new BigInteger((ReadOnlySpan<byte>)raw, isUnsigned: false, isBigEndian: true);
        BigInteger fromSpanUnsignedBE = new BigInteger((ReadOnlySpan<byte>)raw, isUnsigned: true, isBigEndian: true);

        Span<byte> stackBuf = stackalloc byte[10];
        for (int i = 0; i < stackBuf.Length; i++) stackBuf[i] = (byte)((x + i * 37) & 0xFF);
        stackBuf[0] |= 0x80; // force high bit on big-endian sign check
        BigInteger fromStackSignedBE = new BigInteger((ReadOnlySpan<byte>)stackBuf, isUnsigned: false, isBigEndian: true);
        BigInteger fromStackUnsignedBE = new BigInteger((ReadOnlySpan<byte>)stackBuf, isUnsigned: true, isBigEndian: true);
        BigInteger fromEmpty = new BigInteger(ReadOnlySpan<byte>.Empty, isUnsigned: true, isBigEndian: false);

        int h = BytesHash(c0) ^ BytesHash(c1) ^ BytesHash(cm1);
        h = unchecked(h * 31 + BytesHash(bi));
        h = unchecked(h * 31 + BytesHash(bu));
        h = unchecked(h * 31 + BytesHash(bl));
        h = unchecked(h * 31 + BytesHash(bq));
        h = unchecked(h * 31 + BytesHash(imp));
        h = unchecked(h * 31 + BytesHash(fromArr));
        h = unchecked(h * 31 + (fromArr == fromSpanSignedLE ? 1 : 0));
        h = unchecked(h * 31 + BytesHash(fromSpanUnsignedLE));
        h = unchecked(h * 31 + BytesHash(fromSpanSignedBE));
        h = unchecked(h * 31 + BytesHash(fromSpanUnsignedBE));
        h = unchecked(h * 31 + BytesHash(fromStackSignedBE));
        h = unchecked(h * 31 + BytesHash(fromStackUnsignedBE));
        h = unchecked(h * 31 + (fromEmpty.IsZero ? 7 : 0));
        return h;
    }

    // 2. Arithmetic (+, -, *, /, %, DivRem out & tuple, Abs, Negate, ++, --, unary +, negative sign-magnitude normalization)
    public static int ArithmeticAndNormalization(int x)
    {
        BigInteger a = (BigInteger.One << 130) + ((BigInteger)(long)x << 64) + (x % 97);
        if ((x & 1) != 0) a = -a;
        BigInteger b = (BigInteger.One << 70) + ((BigInteger)(uint)x << 17) + 13;
        if (x < 0) b = -b;

        BigInteger sum = a + b;
        BigInteger diff = a - b;
        BigInteger normBack = sum - b; // cancellation back to a
        BigInteger normZero = a + (-a);
        BigInteger normSmall = (BigInteger.One << 200) + x - (BigInteger.One << 200); // multi-limb -> small _bits==null!
        BigInteger prod = a * b;
        BigInteger quot = a / b;
        BigInteger rem = a % b;
        BigInteger qOut = BigInteger.DivRem(a, b, out BigInteger rOut);
        (BigInteger qTup, BigInteger rTup) = BigInteger.DivRem(a, b);
        BigInteger recon = qOut * b + rOut;

        BigInteger inc = a;
        inc++;
        BigInteger dec = inc;
        dec--;
        BigInteger absA = BigInteger.Abs(a);
        BigInteger negA = BigInteger.Negate(a);
        BigInteger posA = +a;

        // int.MinValue boundary normalization: -(int.MinValue) has _bits != null, -(-(int.MinValue)) == int.MinValue
        BigInteger minI = new BigInteger(int.MinValue);
        BigInteger negMinI = -minI;
        BigInteger backMinI = -negMinI;

        int check = (normBack == a ? 1 : 0)
                  | (normZero.IsZero ? 2 : 0)
                  | (normSmall == x && normSmall.GetHashCode() == (x == int.MinValue ? normSmall.GetHashCode() : x) ? 4 : 0)
                  | (qOut == quot && rOut == rem && qTup == quot && rTup == rem ? 8 : 0)
                  | (recon == a ? 16 : 0)
                  | (dec == a && posA == a && negA == -a ? 32 : 0)
                  | (backMinI == minI && negMinI == BigInteger.Abs(minI) ? 64 : 0);

        int h = check;
        h = unchecked(h * 31 + BytesHash(sum));
        h = unchecked(h * 31 + BytesHash(diff));
        h = unchecked(h * 31 + BytesHash(prod));
        h = unchecked(h * 31 + BytesHash(quot));
        h = unchecked(h * 31 + BytesHash(rem));
        h = unchecked(h * 31 + BytesHash(absA));
        h = unchecked(h * 31 + BytesHash(negMinI));
        return h;
    }

    // 3. Multi-limb (> 256-bit and > 2048-bit) Pow, Karatsuba multiply, division and Lehmer GCD
    public static int MultiLimbPowDivGcd(int x)
    {
        uint ux = unchecked((uint)x);
        BigInteger baseVal = ((BigInteger)0x123456789ABCDEFUL << 64) + ((BigInteger)ux << 12) + 37;
        if (x < 0) baseVal = -baseVal;

        // Exercise powers with both short and long scratch buffers.
        BigInteger p5 = BigInteger.Pow(baseVal, 5);   // ~640 bits
        BigInteger p21 = BigInteger.Pow(baseVal, 21); // ~2688 bits (> 64 uint limbs -> ArrayPool!)
        BigInteger p0 = BigInteger.Pow(baseVal, 0);
        BigInteger p1 = BigInteger.Pow(baseVal, 1);
        BigInteger pm1Even = BigInteger.Pow(BigInteger.MinusOne, 42);
        BigInteger pm1Odd = BigInteger.Pow(BigInteger.MinusOne, 43);

        BigInteger divisor = BigInteger.Pow(BigInteger.Abs(baseVal), 7) + 1;
        BigInteger q = BigInteger.DivRem(p21, divisor, out BigInteger r);
        BigInteger verified = q * divisor + r;

        // Both factors exceed 32 limbs and are distinct, preventing a square shortcut.
        BigInteger wideProduct = q * (q + BigInteger.One);

        // Multi-limb Lehmer GCD (> 512 bits)
        BigInteger factor = (BigInteger.One << 300) + (ux | 1u);
        BigInteger m1 = factor * ((BigInteger.One << 260) + 19);
        BigInteger m2 = factor * ((BigInteger.One << 260) + 23);
        BigInteger gcd = BigInteger.GreatestCommonDivisor(m1, -m2);
        BigInteger gcdZero = BigInteger.GreatestCommonDivisor(factor, BigInteger.Zero);

        int ok = (p0.IsOne ? 1 : 0)
               | (p1 == baseVal ? 2 : 0)
               | (pm1Even.IsOne ? 4 : 0)
               | (pm1Odd == BigInteger.MinusOne ? 8 : 0)
               | (verified == p21 ? 16 : 0)
               | (gcd >= factor && (m1 % gcd).IsZero && (m2 % gcd).IsZero ? 32 : 0)
               | (gcdZero == factor ? 64 : 0);

        return unchecked(ok * 1009 ^ BytesHash(p5) ^ BytesHash(q) ^ BytesHash(r) ^ BytesHash(gcd) ^ BytesHash(wideProduct));
    }

    // 4. Bitwise (&, |, ^, ~, <<, >>, >>>) across positive, negative, zero, multi-limb, and negative shift counts
    public static int BitwiseAndShifts(int x)
    {
        BigInteger a = (BigInteger.One << 195) + ((BigInteger)unchecked((uint)x) << 97) + 0x5A5A5A5Au;
        if (x < 0) a = -a;
        BigInteger b = (BigInteger.One << 160) + ((BigInteger)unchecked((uint)(x ^ 0x55AA)) << 33) + 0x3C3C3C3Cu;
        if ((x & 2) != 0) b = -b;

        BigInteger band = a & b;
        BigInteger bor = a | b;
        BigInteger bxor = a ^ b;
        BigInteger bnot = ~a;
        BigInteger shl = a << 37;
        BigInteger shr = a >> 37;
        BigInteger ushr = a >>> 37;
        BigInteger shlNeg = a << -19;
        BigInteger shrNeg = a >> -19;
        BigInteger ushrZero = BigInteger.Zero >>> 15;
        BigInteger ushrSmallNeg = new BigInteger(-1) >>> 1;

        // De Morgan & two's complement identities
        bool demorgan = (~(a & b)) == ((~a) | (~b)) && (~(a | b)) == ((~a) & (~b));
        bool complement = (~a) == (-a - BigInteger.One);
        bool shiftRoundtrip = ((a << 65) >> 65) == a;

        int h = (demorgan ? 1 : 0) | (complement ? 2 : 0) | (shiftRoundtrip ? 4 : 0) | (ushrZero.IsZero ? 8 : 0);
        h = unchecked(h * 31 + BytesHash(band));
        h = unchecked(h * 31 + BytesHash(bor));
        h = unchecked(h * 31 + BytesHash(bxor));
        h = unchecked(h * 31 + BytesHash(bnot));
        h = unchecked(h * 31 + BytesHash(shl));
        h = unchecked(h * 31 + BytesHash(shr));
        h = unchecked(h * 31 + BytesHash(ushr));
        h = unchecked(h * 31 + BytesHash(shlNeg));
        h = unchecked(h * 31 + BytesHash(shrNeg));
        h = unchecked(h * 31 + BytesHash(ushrSmallNeg));
        return h;
    }

    // 5. CompareTo, Equals, GetHashCode, boxing/unboxing, constrained virtual Object calls, all comparison operators
    public static int CompareEqualsHashCode(int x)
    {
        BigInteger a = new BigInteger(x);
        BigInteger b = (BigInteger.One << 130) + ((BigInteger)(long)x * 13 + 7);
        BigInteger bCopy = new BigInteger(b.ToByteArray());
        BigInteger bOther = b + BigInteger.One;

        // Small _bits==null values return exact _sign from GetHashCode
        int smallHashOk = 1;
        if (BigInteger.Zero.GetHashCode() != 0) smallHashOk = 0;
        if (BigInteger.One.GetHashCode() != 1) smallHashOk = 0;
        if (BigInteger.MinusOne.GetHashCode() != -1) smallHashOk = 0;
        if (x != int.MinValue && a.GetHashCode() != x) smallHashOk = 0;

        // Multi-limb HashCode determinism within process
        int hb1 = b.GetHashCode();
        int hb2 = bCopy.GetHashCode();
        int multiHashOk = (hb1 == hb2 && hb1 != bOther.GetHashCode()) ? 1 : 0;

        // Boxed Equals / CompareTo
        object boxedB = bCopy;
        object boxedOther = bOther;
        object boxedInt = x;
        bool eqObj1 = b.Equals(boxedB);
        bool eqObj2 = !b.Equals(boxedOther);
        bool eqObj3 = !b.Equals((object)null);
        bool eqObj4 = !b.Equals(boxedInt);
        bool eqGen = object.Equals(boxedB, (object)b) && !object.Equals(boxedB, boxedOther);
        int cmpObj1 = b.CompareTo(boxedB);
        int cmpObj2 = b.CompareTo((object)null);
        BigInteger unboxed = (BigInteger)boxedB;
        bool unboxOk = unboxed == b;

        // Mixed BigInteger / long / ulong comparisons & operators
        long lx = (long)x;
        ulong ulx = unchecked((ulong)(uint)x);
        int ops = (a == lx ? 1 : 0)
                | (lx == a ? 2 : 0)
                | (a != lx + 1 ? 4 : 0)
                | (a < lx + 1 ? 8 : 0)
                | (a <= lx ? 16 : 0)
                | (a > lx - 1 ? 32 : 0)
                | (a >= lx ? 64 : 0)
                | (new BigInteger(ulx) == ulx ? 128 : 0)
                | (ulx == new BigInteger(ulx) ? 256 : 0)
                | (BigInteger.Compare(b, bOther) < 0 ? 512 : 0)
                | (a.CompareTo(lx) == 0 ? 1024 : 0)
                | (new BigInteger(ulx).CompareTo(ulx) == 0 ? 2048 : 0)
                | (a.Equals(lx) && new BigInteger(ulx).Equals(ulx) ? 4096 : 0);

        return unchecked(ops ^ (smallHashOk << 16) ^ (multiHashOk << 17)
            ^ ((eqObj1 && eqObj2 && eqObj3 && eqObj4 && eqGen && cmpObj1 == 0 && cmpObj2 > 0 && unboxOk) ? (1 << 18) : 0));
    }

    // 6. Sign, IsZero, IsOne, IsEven, IsPowerOfTwo, GetBitLength, GetByteCount, ToByteArray, TryWriteBytes (heap & stackalloc)
    public static int PropertiesAndByteSerialization(int x)
    {
        BigInteger v = x == 0 ? BigInteger.Zero
                     : x == 1 ? BigInteger.One
                     : x == -1 ? BigInteger.MinusOne
                     : x == int.MinValue ? -(BigInteger.One << 128)
                     : (BigInteger.One << 127) + x;

        int flags = (v.Sign + 2)
                  | (v.IsZero ? 8 : 0)
                  | (v.IsOne ? 16 : 0)
                  | (v.IsEven ? 32 : 0)
                  | (v.IsPowerOfTwo ? 64 : 0)
                  | (BigInteger.IsPow2(v) ? 128 : 0)
                  | (BigInteger.IsEvenInteger(v) ? 256 : 0)
                  | (BigInteger.IsOddInteger(v) ? 512 : 0)
                  | (BigInteger.IsNegative(v) ? 1024 : 0)
                  | (BigInteger.IsPositive(v) ? 2048 : 0);

        int bitLen = (int)v.GetBitLength();
        int cntSigned = v.GetByteCount(isUnsigned: false);
        byte[] arrLE = v.ToByteArray(isUnsigned: false, isBigEndian: false);
        byte[] arrBE = v.ToByteArray(isUnsigned: false, isBigEndian: true);
        BigInteger rtLE = new BigInteger(arrLE, isUnsigned: false, isBigEndian: false);
        BigInteger rtBE = new BigInteger(arrBE, isUnsigned: false, isBigEndian: true);

        // TryWriteBytes: heap span + stackalloc span + too-small span failure
        byte[] heapDst = new byte[cntSigned + 4];
        bool okHeap = v.TryWriteBytes(heapDst.AsSpan(2, cntSigned), out int writtenHeap, isUnsigned: false, isBigEndian: true);
        BigInteger rtHeap = new BigInteger(heapDst.AsSpan(2, writtenHeap), isUnsigned: false, isBigEndian: true);

        Span<byte> stackDst = stackalloc byte[64];
        bool okStack = v.TryWriteBytes(stackDst, out int writtenStack, isUnsigned: false, isBigEndian: false);
        BigInteger rtStack = new BigInteger(stackDst.Slice(0, writtenStack), isUnsigned: false, isBigEndian: false);

        Span<byte> tinyDst = stackalloc byte[cntSigned > 1 ? cntSigned - 1 : 0];
        bool okTiny = v.TryWriteBytes(tinyDst, out int writtenTiny, isUnsigned: false, isBigEndian: false);

        int unsignedOk = 1;
        if (v.Sign >= 0)
        {
            int cntU = v.GetByteCount(isUnsigned: true);
            byte[] arrU = v.ToByteArray(isUnsigned: true, isBigEndian: true);
            BigInteger rtU = new BigInteger(arrU, isUnsigned: true, isBigEndian: true);
            if (arrU.Length != cntU || rtU != v) unsignedOk = 0;
        }

        int rtOk = (arrLE.Length == cntSigned && arrBE.Length == cntSigned
                 && rtLE == v && rtBE == v
                 && okHeap && writtenHeap == cntSigned && rtHeap == v
                 && okStack && writtenStack == cntSigned && rtStack == v
                 && !okTiny && writtenTiny == 0 && unsignedOk == 1) ? 1 : 0;

        return unchecked(flags ^ (bitLen * 4099) ^ (cntSigned * 131) ^ (rtOk << 24) ^ BytesHash(v));
    }

    // 7. GC rooting & reclamation of internal uint[] _bits arrays across GC.Collect
    public static int GcRootingAndReclamation(int x)
    {
        // Retain live BigInteger locals and (BigInteger, BigInteger) tuple across GC.Collect
        BigInteger liveA = (BigInteger.One << 400) + ((BigInteger)unchecked((uint)x) << 200) + 12345;
        BigInteger liveB = (BigInteger.One << 250) + 777;
        (BigInteger liveQ, BigInteger liveR) = BigInteger.DivRem(liveA, liveB);
        int expectedHash = BytesHash(liveA) ^ BytesHash(liveQ) ^ BytesHash(liveR);

        // Allocate many large transient multi-limb BigIntegers (~128 limbs each) then drop references
        GC.Collect();
        long memBefore = GC.GetTotalMemory(true);
        BigInteger acc = BigInteger.Zero;
        for (int i = 0; i < 48; i++)
        {
            BigInteger big = (BigInteger.One << 4096) + i + x;
            BigInteger sum = big + (big << 32) + 1;
            acc = sum & 0x7F; // drop big & sum immediately!
        }
        long memDuring = GC.GetTotalMemory(false);
        GC.Collect();
        long memAfter = GC.GetTotalMemory(true);

        // Verify liveA, liveB, liveQ, liveR survived GC intact AND dead uint[] _bits were reclaimed
        int survived = (BytesHash(liveA) ^ BytesHash(liveQ) ^ BytesHash(liveR)) == expectedHash
                    && (liveQ * liveB + liveR == liveA) ? 1 : 0;
        int reclaimed = (memDuring > memAfter && memAfter <= memBefore + 65536) ? 1 : 0;
        return unchecked((survived << 16) | (reclaimed << 8) | (acc.GetHashCode() & 0x7F));
    }

    // 8. Exceptions: DivideByZeroException, ArgumentOutOfRangeException (ActualValue + ParamName + SR),
    //    ArgumentNullException, ArgumentException, OverflowException
    public static int ExceptionContracts(int x)
    {
        int h = 0;
        BigInteger a = (BigInteger.One << 120) + x;
        BigInteger z = BigInteger.Zero;

        try { h ^= BytesHash(a / z); }
        catch (DivideByZeroException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }

        try { h ^= BytesHash(a % z); }
        catch (DivideByZeroException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }

        try { h ^= BytesHash(BigInteger.DivRem(a, z, out _)); }
        catch (DivideByZeroException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }

        try { h ^= BytesHash(BigInteger.Pow(a, -3)); }
        catch (ArgumentOutOfRangeException e)
        {
            int actualOk = (e.ActualValue is int av && av == -3) ? 1 : 0;
            h = unchecked(h * 31 + e.HResult ^ TextHash(e.ParamName ?? "") ^ TextHash(e.Message) ^ actualOk);
        }

        try { h ^= BytesHash(new BigInteger((byte[])null)); }
        catch (ArgumentNullException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.ParamName ?? "") ^ TextHash(e.Message)); }

        try { h ^= a.CompareTo("not-a-bigint"); }
        catch (ArgumentException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.ParamName ?? "") ^ TextHash(e.Message)); }

        try { byte[] u = (-BigInteger.One).ToByteArray(isUnsigned: true); h ^= u.Length; }
        catch (OverflowException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }

        try { Span<byte> dst = stackalloc byte[8]; _ = (-BigInteger.One).TryWriteBytes(dst, out _, isUnsigned: true); }
        catch (OverflowException e) { h = unchecked(h * 31 + e.HResult ^ TextHash(e.Message)); }

        return h;
    }

    // 9. Uncaught DivideByZeroException for same-context recovery tests
    public static int UncaughtDivZero(int x)
    {
        BigInteger a = (BigInteger.One << 100) + x;
        return (a / BigInteger.Zero).Sign;
    }

    public static void Main()
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        (string name, Converter<int, int> fn)[] methods = [
            ("SharedHashCode", SharedHashCode),
            ("ConstructorsAndConstants", ConstructorsAndConstants),
            ("ArithmeticAndNormalization", ArithmeticAndNormalization),
            ("MultiLimbPowDivGcd", MultiLimbPowDivGcd),
            ("BitwiseAndShifts", BitwiseAndShifts),
            ("CompareEqualsHashCode", CompareEqualsHashCode),
            ("PropertiesAndByteSerialization", PropertiesAndByteSerialization),
            ("GcRootingAndReclamation", GcRootingAndReclamation),
            ("ExceptionContracts", ExceptionContracts),
        ];
        foreach (var (name, fn) in methods)
            Console.WriteLine($"BigIntegerCases\t{name}\t" + string.Join("\t", Array.ConvertAll(xs, fn)));
    }
}
