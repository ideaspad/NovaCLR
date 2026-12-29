using System;
using System.Drawing;
using System.Numerics;
using System.Runtime.CompilerServices;

internal sealed class GeometryLink32
{
    internal object Value;
    internal GeometryLink32 Next;
}

public static class GeometryLifetime32Cases
{
    private static GeometryLink32 graph;
    private static object saved;
    private static object fault;

    private static int Bits(float x) => BitConverter.SingleToInt32Bits(x);

    public static int BoxAcrossGraph(int x)
    {
        var old = graph;
        var m = Matrix4x4.Identity;
        m.M14 = x & 255;
        m.M41 = -0f;
        m.M43 = (x >> 12) & 255;
        graph = new GeometryLink32 { Next = new GeometryLink32 { Value = m } };
        m.M43 = 90f;
        graph.Value = m;
        GC.Collect();
        object copy = graph.Next.Value;
        int before = old == null ? x : Bits(((Matrix4x4)old.Next.Value).M43);
        return before ^ Bits(((Matrix4x4)graph.Value).M43) ^ Bits(((Matrix4x4)copy).M14)
            ^ Bits(((Matrix4x4)copy).M41) ^ Bits(((Matrix4x4)copy).M43);
    }

    public static int SplitSnapshot(int x)
    {
        object old = saved;
        var m = new Matrix3x2(2f, -3f, 5f, 8f, -0f, x & 127);
        saved = m;
        m.M32 = 40;
        GC.Collect();
        var copy = (Matrix3x2)saved;
        copy.M31 = 21;
        int before = old == null ? ~x : Bits(((Matrix3x2)old).M32);
        return before ^ Bits(((Matrix3x2)saved).M31) ^ Bits(copy.M31) ^ Bits(copy.M32) ^ Bits(m.M32);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Publish(int x)
    {
        fault = new Quaternion(x & 31, -0f, 0.125f, 3f);
        throw new InvalidOperationException();
    }

    public static int PublishAndUnwind(int x)
    {
        object old = fault;
        try { Publish(x); }
        catch (InvalidOperationException)
        {
            GC.Collect();
            int before = old == null ? x : Bits(((Quaternion)old).X);
            return before ^ Bits(((Quaternion)fault).Y) ^ Bits(((Quaternion)fault).X);
        }
        return ~x;
    }

    public static int PlaneAliases(int x)
    {
        object box = new Plane(1f, 2f, x & 63, -0f);
        var a = (Plane)box;
        a.Normal = new Vector3(3f, 4f, 5f);
        object copy = a;
        GC.Collect();
        return Bits(((Plane)box).Normal.Z) ^ Bits(((Plane)copy).Normal.Z) ^ Bits(((Plane)box).D);
    }

    public static int EmptyMatrix(int x)
    {
        object m = default(Matrix4x4);
        GC.Collect();
        return Bits(((Matrix4x4)m).M44) ^ Bits(((Matrix4x4)m).M23) ^ x;
    }

    public static int NestedWrites(int x)
    {
        var plane = new Plane(1f, 2f, 3f, -4f);
        plane.Normal.Y = plane.Normal.Y + (x & 7);
        object first = plane;
        plane.Normal.Z = x & 31;
        object second = plane;
        GC.Collect();
        return Bits(((Plane)first).Normal.Z) ^ Bits(((Plane)second).Normal.Z)
            ^ Bits(((Plane)second).Normal.Y) ^ Bits(((Plane)second).D);
    }

    public static int WrongStaticType(int x)
    {
        object item = new Quaternion(x, 2, 3, 4);
        try { return Bits(((Plane)item).D); }
        catch (InvalidCastException) { return x; }
    }

    public static int NullStaticType(int x)
    {
        object item = x == 0 ? null : (object)new Matrix3x2(1, 2, 3, 4, 5, x & 127);
        try { return Bits(((Matrix3x2)item).M32); }
        catch (NullReferenceException) { return 42; }
    }

    public static int DrawingAliases(int x)
    {
        object point = new Point(x, ~x);
        var p = (Point)point;
        object size = new Size(p.X, p.Y);
        GC.Collect();
        var s = (Size)size;
        if (object.Equals(point, size)) return ~x;
        return p.X ^ s.Height ^ s.Width;
    }

    public static int RepeatedBoxing(int x)
    {
        var m = Matrix4x4.Identity;
        var holder = new GeometryLink32();
        int result = x;
        for (int i = 0; i < 128; ++i)
        {
            m.M41 = i;
            holder.Value = m;
            if ((i & 31) == 0) GC.Collect(0);
            result = unchecked(result * 31 + (int)((Matrix4x4)holder.Value).M41);
        }
        GC.Collect();
        return result ^ (int)((Matrix4x4)holder.Value).M41;
    }
}
