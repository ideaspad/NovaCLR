using System;
using System.Numerics;
using System.Runtime.CompilerServices;

public static class Bindgen32Cases
{
    private struct Point
    {
        internal long A;
        internal double B;
    }

    private class Base
    {
        internal float Real;
    }

    private sealed class Cell : Base
    {
        internal long Count;
        internal double Total;
    }

    private static long counter;
    private static float rate;
    private static double sum;

    private static ref long Counter() => ref counter;

    private static ref long CellCount(int x)
    {
        var cell = new Cell { Count = ((long)x << 24) + 512 };
        return ref cell.Count;
    }

    public static int TemporaryFieldOwner(int x)
    {
        ref long field = ref CellCount(x);
        GC.Collect();
        field += 47;
        return Fold(field);
    }

    public static int StaticFieldReturn(int x)
    {
        counter = (long)x << 32;
        Counter() += 210L;
        return Fold(counter);
    }

    public static int StaticFieldState(int x)
    {
        float last = Swap(ref rate, x);
        double next = Swap(ref sum, x * 3.25);
        return Bits(last) ^ Bits(rate) ^ Fold(BitConverter.DoubleToInt64Bits(next + sum));
    }

    public static int ObjectField(int x)
    {
        var c = new Cell { Count = x, Total = 3.75 };
        long a = Swap(ref c.Count, x * 7919L);
        double b = Swap(ref c.Total, x * 0.75);
        return Fold(a + c.Count) ^ Fold(BitConverter.DoubleToInt64Bits(b - c.Total));
    }

    public static int InheritedField(int x)
    {
        Base c = new Cell { Real = x };
        float old = Swap(ref c.Real, 123);
        return Bits(old) ^ Bits(c.Real);
    }

    public static int ValueField(int x)
    {
        var v = new Point { A = x, B = 3 };
        var copy = v;
        Swap(ref v.A, 0x41234567abcL);
        Swap(ref v.B, x * 0.125);
        return Fold(v.A + copy.A) + Fold(BitConverter.DoubleToInt64Bits(v.B + copy.B));
    }

    public static int NullField(int x)
    {
        Cell c = x > 0 ? new Cell() : null;
        try
        {
            Swap(ref c.Count, x);
            return (int)c.Count;
        }
        catch (NullReferenceException)
        {
            return x - 13;
        }
    }

    private static int Bits(float x) => BitConverter.SingleToInt32Bits(x);

    private static int Fold(long x) => (int)(x ^ (x >> 32));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static long Swap(ref long target, long value)
    {
        long old = target;
        target = value;
        return old;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ulong Rotate(ref ulong target)
    {
        ulong old = target;
        target = (old << 17) | (old >> 47);
        return old;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static float Swap(ref float target, float value)
    {
        float old = target;
        GC.Collect();
        target = value;
        return old;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static double Swap(ref double target, double value)
    {
        double old = target;
        target = value;
        return old;
    }

    private static void Fill(out long a, out float b, out double c, int x)
    {
        a = ((long)x << 33) + 4195;
        b = (x & 255) * -0.375f;
        c = x * 0.25;
    }

    private static ref long Pick(ref long a, ref long b, int x)
    {
        if ((x & 1) == 0) return ref a;
        return ref b;
    }

    private static ref float Identity(ref float a) => ref a;
    private static ref double Identity(ref double a) => ref a;

    public static int I64Swap(int x)
    {
        long a = 0x7412345612 + x;
        long b = Swap(ref a, ((long)x << 29) - 303);
        return Fold(a) * 3 + Fold(b);
    }

    public static int U64Rotate(int x)
    {
        ulong a = ((ulong)(uint)x << 32) | 0x89abcdef;
        ulong b = Rotate(ref a);
        return Fold((long)a) + (int)(b >> 32);
    }

    public static int ByRefReturn(int x)
    {
        long a = x * 1739L;
        long b = 0x121234567;
        ref long c = ref Pick(ref a, ref b, x);
        c += 0x1f114492f;
        return Fold(a) - Fold(b) * 3 + Fold(c);
    }

    public static int F32Swap(int x)
    {
        float a = BitConverter.Int32BitsToSingle(x);
        float b = Swap(ref a, -0f);
        return Bits(a) ^ Bits(b);
    }

    public static int F64Swap(int x)
    {
        double a = BitConverter.Int64BitsToDouble(0x7ff8000000000000L | (uint)x);
        double b = Swap(ref a, -0d);
        return Fold(BitConverter.DoubleToInt64Bits(a)) ^ Fold(BitConverter.DoubleToInt64Bits(b));
    }

    public static int MultipleOutputs(int x)
    {
        Fill(out long a, out float b, out double c, x);
        return Fold(a) ^ Bits(b) ^ Fold(BitConverter.DoubleToInt64Bits(c));
    }

    public static int AliasedFloats(int x)
    {
        float a = x & 255;
        ref float b = ref Identity(ref a);
        b += 27f;
        a *= 2f;
        return Bits(b);
    }

    public static int AliasedDoubles(int x)
    {
        double a = x;
        ref double b = ref Identity(ref Identity(ref a));
        b /= 8d;
        a += 0.125;
        return Fold(BitConverter.DoubleToInt64Bits(b));
    }

    public static int PlaneNested(int x)
    {
        var plane = new Plane(3, x & 255, 5, -12);
        plane.Normal.Y += 6.5f;
        return Bits(plane.Normal.Y) + Bits(plane.Normal.Z) + Bits(plane.D);
    }

    public static int PlaneReturnedReference(int x)
    {
        var plane = new Plane(3, 4, 5, x);
        ref float p = ref Identity(ref plane.Normal.X);
        plane.Normal = new Vector3(12, 13, 14);
        p *= -4;
        return Bits(p) ^ Bits(plane.Normal.Y) ^ Bits(plane.D);
    }

    public static int PlaneScalarReference(int x)
    {
        var plane = new Plane(3, 4, 5, 6);
        float old = Swap(ref plane.D, x);
        return Bits(old) ^ Bits(plane.Normal.Y) ^ Bits(plane.D);
    }

    public static int Matrix3Field(int x)
    {
        var m = Matrix3x2.Identity;
        m.M32 -= x;
        return Bits(m.M11) ^ Bits(m.M32);
    }

    public static int Matrix4Field(int x)
    {
        var m = Matrix4x4.Identity;
        float a = Swap(ref m.M33, x);
        return Bits(m.M33) - Bits(m.M11) + Bits(a);
    }

    public static int QuaternionField(int x)
    {
        var q = new Quaternion(x, 2, 3, 4);
        q.X *= -0.5f;
        q.W += q.X;
        return Bits(q.W) ^ Bits(q.X);
    }

    public static int AliasAfterException(int x)
    {
        var q = new Quaternion(x, 2, 3, 4);
        ref float alias = ref q.W;
        try
        {
            Swap(ref alias, 5);
            if (x != 0) throw new InvalidOperationException();
        }
        catch (InvalidOperationException)
        {
            alias += 7f;
        }
        return Bits(q.W);
    }
}
