using System;
using System.Numerics;
using M3 = System.Numerics.Matrix3x2;
using M4 = System.Numerics.Matrix4x4;
using Q = System.Numerics.Quaternion;
using P = System.Numerics.Plane;
using V2 = System.Numerics.Vector2;
using V3 = System.Numerics.Vector3;
using V4 = System.Numerics.Vector4;

public static class Geometry32Cases
{
    // Matrix / quaternion implementations can vary in the last few bits when
    // using hardware fused operations. Quantize before combining components.
    private static int S(float value) => (int)MathF.Round(value * 1000f);
    private static int Mix(int a, int b) => unchecked(a * 31 + b);
    private static int H(V2 v) => Mix(S(v.X), S(v.Y));
    private static int H(V3 v) => Mix(Mix(S(v.X), S(v.Y)), S(v.Z));
    private static int H(V4 v) => Mix(Mix(S(v.X), S(v.Y)), Mix(S(v.Z), S(v.W)));
    private static int H(Q q) => Mix(Mix(S(q.X), S(q.Y)), Mix(S(q.Z), S(q.W)));
    private static int H(P plane) => Mix(H(plane.Normal), S(plane.D));
    private static int H(M3 m) => Mix(Mix(H(m.X), H(m.Y)), H(m.Z));
    private static int H(M4 m) => Mix(Mix(H(m.X), H(m.Y)), Mix(H(m.Z), H(m.W)));

    public static int Matrix3Fields(int x)
    {
        var m = new M3(1, 2, 3, 4, 5, (x & 3) + 1);
        var original = m;
        m.M11 = m.M11 + 1; m.M12 = m.M12 + 2;
        m.M21 = m.M21 + 3; m.M22 = m.M22 + 4;
        m.M31 = m.M31 + 5; m.M32 = m.M32 + 6;
        return Mix(H(original), H(m));
    }

    public static int Matrix4Fields(int x)
    {
        var m = new M4(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,x & 31);
        var original = m;
        m.M11 = m.M11 + 1; m.M12 = m.M12 + 2; m.M13 = m.M13 + 3; m.M14 = m.M14 + 4;
        m.M21 = m.M21 + 1; m.M22 = m.M22 + 2; m.M23 = m.M23 + 3; m.M24 = m.M24 + 4;
        m.M31 = m.M31 + 1; m.M32 = m.M32 + 2; m.M33 = m.M33 + 3; m.M34 = m.M34 + 4;
        m.M41 = m.M41 + 1; m.M42 = m.M42 + 2; m.M43 = m.M43 + 3; m.M44 = m.M44 + 4;
        return Mix(H(original), H(m));
    }

    public static int Matrix3Rows(int x)
    {
        var m = M3.Identity;
        int seed = m.IsIdentity ? 1 : 0;
        m.X = new V2(1, 2);
        m.Y = new V2(x & 7, 4);
        m.Z = new V2(5, 6);
        m[1] = m[0] + m.GetRow(1);
        m[1,1] = m[2,0] + m.GetElement(0,1);
        m.Translation = m.Translation + m.Y;
        var changed = m.WithRow(1, m.Z).WithElement(2, 0, 77);
        return Mix(seed, Mix(H(changed), H(m)));
    }

    public static int Matrix4Rows(int x)
    {
        var m = M4.Identity;
        int seed = m.IsIdentity ? 1 : 0;
        m.X = new V4(1, 2, 5, 6);
        m.Y = new V4(x & 7, 4, 1, 2);
        m.Z = new V4(5, 6, 7, 8);
        m.W = new V4(9, 10, 11, 12);
        m[1] = m[0] + m.GetRow(1);
        m[1,1] = m[2,0] + m.GetElement(0,1);
        m.Translation = m.Translation + V3.One;
        var changed = m.WithRow(1, m.Z).WithElement(2, 0, 77);
        return Mix(seed, Mix(H(changed), H(m)));
    }

    public static int InvertSmall(int x)
    {
        var a = M3.CreateScale(2, 4) * M3.CreateTranslation(x & 7, 3);
        if (!M3.Invert(a, out var b) || !(a * b).IsIdentity) return 0;
        int value = Mix(S(a.GetDeterminant()), H(b));
        if (M3.Invert(M3.Create(1f), out b) || !float.IsNaN(b.M21)) return 1;
        return value;
    }

    public static int InvertLarge(int x)
    {
        var a = M4.CreateScale(2, 4, 8) * M4.CreateTranslation(x & 7, 3, 4);
        if (!M4.Invert(a, out var b) || !(a * b).IsIdentity) return 0;
        int value = Mix(S(a.GetDeterminant()), H(b));
        if (M4.Invert(M4.Create(1f), out b) || !float.IsNaN(b.M21)) return 1;
        return value;
    }

    public static int Decomposition(int x)
    {
        var m = M4.CreateScale((x & 1) == 0 ? 2f : -2f, 1, 4) * M4.CreateTranslation(3, 1, 2);
        if (!M4.Decompose(m, out var scale, out var rotation, out var translation)) return 0;
        return Mix(H(scale), Mix(H(rotation), H(translation)));
    }

    public static int InvalidIndices(int x)
    {
        var m = M3.Identity;
        var b = M4.Identity;
        var q = Q.Identity;
        int flags = 0;
        try { m[2, 2] = x; } catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { b.WithRow(-1, V4.One); } catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { q[4] = x; } catch (ArgumentOutOfRangeException) { flags |= 4; }
        return m.IsIdentity && b.IsIdentity && q.IsIdentity ? flags ^ x : 0;
    }

    public static int QuaternionFields(int x)
    {
        var q = new Q(1, 2, 3, 4);
        var copy = q;
        q.X = x & 7; q.Y = 4; q.Z = 8; q.W = 13;
        q[2] = q[0] + q[1];
        return Mix(H(copy), Mix(H(q), H(Q.Zero)));
    }

    public static int PlaneFields(int x)
    {
        var p = new P(1, 2, 3, 4);
        var copy = p;
        p.Normal = new V3(1, x & 7, 9);
        p.D = p.D + 5;
        return Mix(H(copy), H(p));
    }

    public static int M3Arithmetic(int x)
    {
        float f = 1 + (x & 3);
        var a = M3.Create(1, f, 0, 2, 5, 3);
        var b = M3.Create(V2.UnitY, V2.UnitX, V2.One);
        int h = H(a + b);
        h = Mix(h, H(a - b));
        h = Mix(h, H(-a));
        h = Mix(h, H(a * b));
        h = Mix(h, H(a * 2));
        h = Mix(h, H(M3.Add(a, b)));
        h = Mix(h, H(M3.Subtract(a, b)));
        h = Mix(h, H(M3.Negate(a)));
        h = Mix(h, H(M3.Multiply(a, b)));
        h = Mix(h, H(M3.Multiply(a, 3f)));
        h = Mix(h, H(M3.Lerp(a, b, 0.25f)));
        h = Mix(h, H(M3.Create(f)));
        h = Mix(h, H(M3.Create(new V2(f, 2))));
        return h;
    }

    public static int M4Arithmetic(int x)
    {
        float f = 1 + (x & 3);
        var a = M4.Create(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,f);
        var b = M4.Create(V4.UnitY, V4.UnitX, V4.UnitW, V4.UnitZ);
        int h = H(a + b);
        h = Mix(h, H(a - b));
        h = Mix(h, H(-a));
        h = Mix(h, H(a * b));
        h = Mix(h, H(a * 2));
        h = Mix(h, H(M4.Add(a, b)));
        h = Mix(h, H(M4.Subtract(a, b)));
        h = Mix(h, H(M4.Negate(a)));
        h = Mix(h, H(M4.Multiply(a, b)));
        h = Mix(h, H(M4.Multiply(a, 3f)));
        h = Mix(h, H(M4.Lerp(a, b, 0.25f)));
        h = Mix(h, H(M4.Create(f)));
        h = Mix(h, H(M4.Create(new V4(f, 2, 1, 3))));
        h = Mix(h, H(new M4(M3.Create(f))));
        h = Mix(h, H(M4.Create(M3.Create(f))));
        h = Mix(h, H(M4.Transpose(a)));
        return h;
    }

    public static int QArithmetic(int x)
    {
        float f = 1 + (x & 3);
        var a = Q.Create(f, 2, 3, 4);
        var b = Q.Create(V3.UnitY, 0.5f);
        int h = H(a + b);
        h = Mix(h, H(a - b));
        h = Mix(h, H(-a));
        h = Mix(h, H(a * b));
        h = Mix(h, H(a * 2));
        h = Mix(h, H(Q.Add(a, b)));
        h = Mix(h, H(Q.Subtract(a, b)));
        h = Mix(h, H(Q.Negate(a)));
        h = Mix(h, H(Q.Multiply(a, b)));
        h = Mix(h, H(Q.Multiply(a, 3f)));
        h = Mix(h, H(Q.Lerp(a, b, 0.25f)));
        h = Mix(h, H(a / b));
        h = Mix(h, H(Q.Divide(a, b)));
        h = Mix(h, H(Q.Inverse(a)));
        h = Mix(h, BitConverter.SingleToInt32Bits(Q.Inverse(a).Z));
        h = Mix(h, H(Q.Inverse(Q.Create(f / 16384, 0, 0, 0))));
        h = Mix(h, H(Q.Inverse(Q.Create(1f / 4096, 1f / 4096, 0, 0))));
        h = Mix(h, H(Q.Divide(a, default)));
        h = Mix(h, H(Q.Conjugate(a)));
        h = Mix(h, H(Q.Concatenate(a, b)));
        h = Mix(h, H(Q.Normalize(a)));
        h = Mix(h, S(Q.Dot(a, b)));
        h = Mix(h, S(a.Length()));
        h = Mix(h, S(a.LengthSquared()));
        h = Mix(h, H(Q.Slerp(Q.Normalize(a), Q.Normalize(b), 0.375f)));
        return h;
    }

    public static int Affine2D(int x)
    {
        float f = 1 + (x & 3);
        var v = new V2(f, 3);
        var p = new V2(2, 1);
        int h = H(M3.CreateRotation(0.5f));
        h = Mix(h, H(M3.CreateRotation(MathF.PI / 2, v)));
        h = Mix(h, H(M3.CreateScale(f)));
        h = Mix(h, H(M3.CreateScale(v)));
        h = Mix(h, H(M3.CreateScale(f, p)));
        h = Mix(h, H(M3.CreateScale(v, p)));
        h = Mix(h, H(M3.CreateScale(f, 3, p)));
        h = Mix(h, H(M3.CreateTranslation(v)));
        h = Mix(h, H(M3.CreateSkew(0.25f, 0.75f)));
        h = Mix(h, H(M3.CreateSkew(0.25f, 0.75f, p)));
        return h;
    }

    public static int Affine3D(int x)
    {
        float f = 1 + (x & 3);
        var v = new V3(f, 3, 2);
        var p = new V3(2, 1, 5);
        int h = H(M4.CreateRotationX(0.5f));
        h = Mix(h, H(M4.CreateRotationX(0.25f, v)));
        h = Mix(h, H(M4.CreateRotationY(0.5f)));
        h = Mix(h, H(M4.CreateRotationY(0.25f, v)));
        h = Mix(h, H(M4.CreateRotationZ(0.5f)));
        h = Mix(h, H(M4.CreateRotationZ(0.25f, v)));
        h = Mix(h, H(M4.CreateScale(f)));
        h = Mix(h, H(M4.CreateScale(v)));
        h = Mix(h, H(M4.CreateScale(f, p)));
        h = Mix(h, H(M4.CreateScale(v, p)));
        h = Mix(h, H(M4.CreateScale(f, 3, 2, p)));
        h = Mix(h, H(M4.CreateTranslation(v)));
        return h;
    }

    public static int Rotation(int x)
    {
        float angle = 0.125f * ((x & 3) + 1);
        var q = Q.CreateFromAxisAngle(V3.UnitY, angle);
        int h = H(q);
        h = Mix(h, H(Q.CreateFromYawPitchRoll(angle, 0.25f, -0.75f)));
        h = Mix(h, H(Q.CreateFromRotationMatrix(M4.CreateFromQuaternion(q))));
        h = Mix(h, H(M4.CreateFromYawPitchRoll(angle, 0.25f, -0.75f)));
        h = Mix(h, H(M4.CreateFromAxisAngle(V3.UnitZ, angle)));
        h = Mix(h, H(M4.Transform(M4.CreateTranslation(1, 2, 3), q)));
        return h;
    }

    public static int Camera(int x)
    {
        float f = 1 + (x & 3);
        var p = new V3(f, 2, 4);
        var c = new V3(2, 8, 9);
        int h = H(M4.CreateLookAt(c, p, V3.UnitY));
        h = Mix(h, H(M4.CreateLookTo(c, p - c, V3.UnitY)));
        h = Mix(h, H(M4.CreateBillboard(p, c, V3.UnitY, V3.UnitZ)));
        h = Mix(h, H(M4.CreateConstrainedBillboard(p, c, V3.UnitY, V3.UnitZ, V3.UnitX)));
        h = Mix(h, H(M4.CreateWorld(p, V3.UnitZ, V3.UnitY)));
        return h;
    }

    public static int Projection(int x)
    {
        float f = 2 + (x & 3);
        int h = H(M4.CreateOrthographic(f, 4, 1, 9));
        h = Mix(h, H(M4.CreateOrthographicOffCenter(-1, f, -2, 2, 1, 9)));
        h = Mix(h, H(M4.CreatePerspective(f, 4, 1, 9)));
        h = Mix(h, H(M4.CreatePerspectiveFieldOfView(1, f, 1, 9)));
        h = Mix(h, H(M4.CreatePerspectiveOffCenter(-1, f, -2, 2, 1, 9)));
        h = Mix(h, H(M4.CreateViewport(3, 5, f, 12, 1, 9)));
        return h;
    }

    public static int CameraLeftHanded(int x)
    {
        float f = 1 + (x & 3);
        var p = new V3(f, 2, 4);
        var c = new V3(2, 8, 9);
        int h = H(M4.CreateLookAtLeftHanded(c, p, V3.UnitY));
        h = Mix(h, H(M4.CreateLookToLeftHanded(c, p - c, V3.UnitY)));
        h = Mix(h, H(M4.CreateBillboardLeftHanded(p, c, V3.UnitY, V3.UnitZ)));
        h = Mix(h, H(M4.CreateConstrainedBillboardLeftHanded(p, c, V3.UnitY, V3.UnitZ, V3.UnitX)));
        h = Mix(h, H(M4.CreateWorld(p, V3.UnitZ, V3.UnitY)));
        return h;
    }

    public static int ProjectionLeftHanded(int x)
    {
        float f = 2 + (x & 3);
        int h = H(M4.CreateOrthographicLeftHanded(f, 4, 1, 9));
        h = Mix(h, H(M4.CreateOrthographicOffCenterLeftHanded(-1, f, -2, 2, 1, 9)));
        h = Mix(h, H(M4.CreatePerspectiveLeftHanded(f, 4, 1, 9)));
        h = Mix(h, H(M4.CreatePerspectiveFieldOfViewLeftHanded(1, f, 1, 9)));
        h = Mix(h, H(M4.CreatePerspectiveOffCenterLeftHanded(-1, f, -2, 2, 1, 9)));
        h = Mix(h, H(M4.CreateViewportLeftHanded(3, 5, f, 12, 1, 9)));
        return h;
    }

    public static int PlaneMath(int x)
    {
        float f = 1 + (x & 3);
        var a = new P(V3.UnitY, f);
        var b = new P(new V4(1, 2, f, 1));
        int h = H(P.Create(V3.UnitZ, f));
        h = Mix(h, H(P.Create(2, 3, f, 4)));
        h = Mix(h, H(P.Create(V4.One)));
        h = Mix(h, H(P.CreateFromVertices(V3.UnitX, V3.UnitY, V3.UnitZ)));
        h = Mix(h, H(P.Normalize(b)));
        h = Mix(h, S(P.Dot(b, V4.One)));
        h = Mix(h, S(P.DotNormal(b, V3.One)));
        h = Mix(h, S(P.DotCoordinate(b, V3.One)));
        h = Mix(h, H(P.Transform(a, M4.CreateTranslation(3, f, 5))));
        h = Mix(h, H(P.Transform(a, Q.CreateFromAxisAngle(V3.UnitX, 0.5f))));
        h = Mix(h, H(M4.CreateReflection(a)));
        h = Mix(h, H(M4.CreateShadow(V3.One, a)));
        return h;
    }

    public static int VectorTransforms(int x)
    {
        float f = 1 + (x & 3);
        var v2 = new V2(f, 2);
        var v3 = new V3(v2, 3);
        var v4 = new V4(v3, 4);
        var q = new Q(1, 2, 3, 4);
        var m = M3.CreateScale(2, 3) * M3.CreateTranslation(3, 4);
        var n = M4.CreateRotationY(0.5f) * M4.CreateTranslation(1, 2, 3);
        int h = H(V2.Transform(v2, m));
        h = Mix(h, H(V2.Transform(v2, n)));
        h = Mix(h, H(V2.Transform(v2, q)));
        h = Mix(h, H(V2.TransformNormal(v2, m)));
        h = Mix(h, H(V2.TransformNormal(v2, n)));
        h = Mix(h, H(V3.Transform(v3, n)));
        h = Mix(h, H(V3.Transform(v3, q)));
        h = Mix(h, H(V3.TransformNormal(v3, n)));
        h = Mix(h, H(V4.Transform(v2, n)));
        h = Mix(h, H(V4.Transform(v2, q)));
        h = Mix(h, H(V4.Transform(v3, n)));
        h = Mix(h, H(V4.Transform(v3, q)));
        h = Mix(h, H(V4.Transform(v4, n)));
        h = Mix(h, H(V4.Transform(v4, q)));
        return h;
    }

    public static int M3Equality(int x)
    {
        float f = 1 + (x & 3);
        var a = M3.CreateTranslation(f, 3);
        var b = M3.Identity;
        var copy = a;
        object box = a;
        GC.Collect();
        if (!a.Equals(copy) || !a.Equals(box) || a.Equals((object)b)) return 0;
        if (a != copy || a == b || !(a != b) || a.GetHashCode() != copy.GetHashCode()) return 1;
        if (!object.Equals(box, (object)copy)) return 2;
        return Mix(H((M3)box), a.ToString().Length);
    }

    public static int M4Equality(int x)
    {
        float f = 1 + (x & 3);
        var a = M4.CreateTranslation(f, 2, 4);
        var b = M4.Identity;
        var copy = a;
        object box = a;
        GC.Collect();
        if (!a.Equals(copy) || !a.Equals(box) || a.Equals((object)b)) return 0;
        if (a != copy || a == b || !(a != b) || a.GetHashCode() != copy.GetHashCode()) return 1;
        if (!object.Equals(box, (object)copy)) return 2;
        return Mix(H((M4)box), a.ToString().Length);
    }

    public static int QEquality(int x)
    {
        float f = 1 + (x & 3);
        var a = new Q(new V3(1, 2, 3), f);
        var b = Q.Identity;
        var copy = a;
        object box = a;
        GC.Collect();
        if (!a.Equals(copy) || !a.Equals(box) || a.Equals((object)b)) return 0;
        if (a != copy || a == b || !(a != b) || a.GetHashCode() != copy.GetHashCode()) return 1;
        if (!object.Equals(box, (object)copy)) return 2;
        return Mix(H((Q)box), a.ToString().Length);
    }

    public static int PEquality(int x)
    {
        float f = 1 + (x & 3);
        var a = new P(V3.UnitY, f);
        var b = new P(V3.UnitX, 0);
        var copy = a;
        object box = a;
        GC.Collect();
        if (!a.Equals(copy) || !a.Equals(box) || a.Equals((object)b)) return 0;
        if (a != copy || a == b || !(a != b) || a.GetHashCode() != copy.GetHashCode()) return 1;
        if (!object.Equals(box, (object)copy)) return 2;
        return Mix(H((P)box), a.ToString().Length);
    }

    public static int M3BoxedText(int x)
    {
        object a = new M3(1,2,3,4,5,6);
        return a.ToString() == "{ {M11:1 M12:2} {M21:3 M22:4} {M31:5 M32:6} }" ? x ^ 91 : 0;
    }

    public static int NaNEquivalence(int x)
    {
        var matrix = M4.Identity.WithElement(3,3, float.NaN);
        var copy = matrix;
        var q = new Q(float.NaN, 0, -0f, 1);
        var other = new Q(float.NaN, -0f, 0, 1);
        int flags = matrix == copy ? 1 : 0;
        if (matrix.Equals(copy)) flags |= 2;
        if (object.Equals(matrix, copy)) flags |= 4;
        if (q == other) flags |= 8;
        if (q.Equals(other)) flags |= 16;
        if (q.GetHashCode() == other.GetHashCode()) flags |= 32;
        return x ^ flags;
    }

    public static int InvalidProjection(int x)
    {
        int flags = 0;
        try { M4.CreatePerspective(2, 2, 0, 7); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { M4.CreatePerspectiveFieldOfView(MathF.PI, 1, 1, 2); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { M4.CreatePerspectiveOffCenterLeftHanded(-1, 1, -2, 2, 9, 8); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        return flags ^ x;
    }

    public static int AxisNonUnit(int x)
    {
        var axis = new V3(1 + (x & 1), 2, -3);
        return H(M4.CreateFromAxisAngle(axis, 0.75f));
    }

    public static int ScaledQuaternionPlane(int x)
    {
        var q = new Q(1, 2, 3, (x & 3) + 1);
        return H(P.Transform(new P(1, 2, 3, 4), q));
    }

    public static int BillboardNearLeft(int x)
    {
        var p = new V3(1, 2, x & 3);
        return H(M4.CreateBillboardLeftHanded(p, p, V3.UnitY, V3.UnitZ));
    }

    public static int ConstrainedNearLeft(int x)
    {
        var p = new V3(1, 2, x & 3);
        return H(M4.CreateConstrainedBillboardLeftHanded(p, p, V3.UnitY, V3.UnitZ, V3.UnitX));
    }

    public static int Shear4(int x)
    {
        var m = M4.CreateScale(2, 3, 4).WithElement(1, 2, (x & 3) + 1);
        bool ok = M4.Decompose(m, out var scale, out var q, out var t);
        return Mix(H(scale), Mix(H(q), ok ? H(t) : -1));
    }

    public static int ProjectionInfinity(int x)
    {
        var m = M4.CreatePerspectiveFieldOfView(1, 2, 3, float.PositiveInfinity);
        var n = M4.CreatePerspectiveOffCenterLeftHanded(1, 2, 3, 4, 5, float.PositiveInfinity);
        return Mix(H(m), H(n)) ^ x;
    }

    public static int NaNProjection(int x)
    {
        int flags = 0;
        try { M4.CreatePerspective(2, 2, float.NaN, 7); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { M4.CreatePerspectiveFieldOfView(float.NaN, 1, 1, 2); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { M4.CreatePerspectiveOffCenterLeftHanded(-1, 1, -2, 2, 9, float.NaN); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        return flags ^ x;
    }
}
