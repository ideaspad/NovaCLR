using System;
using System.Drawing;

public static class Geometry27Cases
{
    private static int Mix(int x, int a, int b) => unchecked(x * 137 + a * 31 + b);
    private static int P(int x, Point p) => Mix(x, p.X, p.Y);
    private static int F(int x, PointF p) => Mix(x, (int)(p.X * 4), (int)(p.Y * 4));
    private static int S(int x, Size s) => Mix(x, s.Width, s.Height);
    private static int G(int x, SizeF s) => Mix(x, (int)(s.Width * 4), (int)(s.Height * 4));
    private static int R(int x, Rectangle r) => Mix(Mix(x, r.X, r.Y), r.Width, r.Height);
    private static int B(int x, RectangleF r) =>
        Mix(Mix(x, (int)(r.X * 4), (int)(r.Y * 4)), (int)(r.Width * 4), (int)(r.Height * 4));

    public static int PointBasics(int x)
    {
        var p = new Point(x);
        var copy = p;
        p.Offset(new Point(3, 4));
        p.Offset(4, -5);
        p.X += 1;
        p.Y -= 1;
        if (p == copy || !(p != copy) || p.Equals(copy)) return 1;
        return P(P(x, copy), p);
    }

    public static int PointChanges(int x)
    {
        var p = new Point(new Size(x, 3));
        var s = (Size)p;
        x = P(x, Point.Add(p, s));
        x = P(x, Point.Subtract(p, s));
        return P(P(x, p + s), p - s);
    }

    public static int PointFractions(int x)
    {
        PointF f = new Point(x & 63, 4);
        f.X -= 1.5f;
        f.Y += 0.5f;
        x = P(x, Point.Round(f));
        return P(P(x, Point.Ceiling(f)), Point.Truncate(f));
    }

    public static int PointFloatOps(int x)
    {
        var p = new PointF(x & 7, 5.25f);
        var s = new Size(7, -3);
        SizeF f = s;
        x = F(F(x, p + s), p + f);
        x = F(F(x, p - s), p - f);
        x = F(F(x, PointF.Add(p, s)), PointF.Add(p, f));
        x = F(F(x, PointF.Subtract(p, s)), PointF.Subtract(p, f));
        if (p == PointF.Empty || p.Equals(PointF.Empty)) return 0;
        return p != PointF.Empty ? x : -1;
    }

    public static int SizeOps(int x)
    {
        var a = new Size(new Point(x, 4));
        var b = new Size(7, -3);
        a.Height += 7;
        a.Width -= 2;
        x = S(S(x, a + b), a - b);
        x = S(S(x, Size.Add(a, b)), Size.Subtract(a, b));
        x = S(S(x, a * 5), 2 * a);
        if (a == b || !(a != b) || a.Equals(b)) return x;
        return P(S(x, a / 2), (Point)a);
    }

    public static int SizeFloats(int x)
    {
        var a = new Size(x & 15, 4);
        var b = new SizeF(new PointF(-1.75f, 3.5f));
        var c = new SizeF(b);
        c.Width += 1.5f;
        c.Height -= 2;
        if (b == c || !(b != c) || b.Equals(c)) return x;
        x = G(G(x, a * 1.5f), 2.5f * a);
        x = G(G(x, a / 2.5f), b / 2.5f);
        x = G(G(x, b * 1.5f), 2.5f * b);
        x = G(G(x, b + c), b - c);
        x = G(G(x, SizeF.Add(b, c)), SizeF.Subtract(b, c));
        return F(F(S(x, c.ToSize()), c.ToPointF()), (PointF)c);
    }

    public static int SizeFractions(int x)
    {
        var s = new SizeF((x & 15) - 1.5f, 2.5f);
        return S(S(S(x, Size.Ceiling(s)), Size.Round(s)), Size.Truncate(s));
    }

    public static int SizeDivideZero(int x)
    {
        try { return (new Size(x, 3) / (x & 1)).Height; }
        catch (DivideByZeroException) { return 23; }
    }

    public static int Empty(int x)
    {
        if (!Point.Empty.IsEmpty || !Size.Empty.IsEmpty || !Rectangle.Empty.IsEmpty) return 1;
        if (!PointF.Empty.IsEmpty || !SizeF.Empty.IsEmpty || !RectangleF.Empty.IsEmpty) return 2;
        if (new Rectangle(1, 2, 0, 0).IsEmpty || !new RectangleF(1, 2, 0, 0).IsEmpty) return 3;
        return x;
    }

    public static int RectEdges(int x)
    {
        var r = Rectangle.FromLTRB(x, 3, 9, 10);
        var a = new Rectangle(r.Location, r.Size);
        if (a != r || !(a == r) || !a.Equals(r)) return 1;
        a.X += 1;
        a.Y -= 1;
        a.Width += 2;
        a.Height -= 3;
        x = Mix(Mix(x, a.Left, a.Top), a.Right, a.Bottom);
        return R(x, a);
    }

    public static int RectOffsets(int x)
    {
        var p = new Point(x, 2);
        var s = new Size(8, 3);
        var r = new Rectangle(1, 2, 3, 4);
        r.Location = p;
        r.Size = s;
        r.Offset(2, -3);
        r.Offset(p);
        r.Inflate(2, 3);
        r.Inflate(s);
        return R(R(x, r), Rectangle.Inflate(r, -3, 1));
    }

    public static int RectSet(int x)
    {
        var a = new Rectangle(0, 1, 8, 7);
        var b = new Rectangle(x & 15, 2, 5, 2);
        x = Mix(x, a.Contains(b) ? 2 : 1, a.Contains(b.Location) ? 4 : 3);
        x = Mix(x, a.Contains(b.X, b.Y) ? 1 : 0, a.IntersectsWith(b) ? 3 : 2);
        x = R(R(x, Rectangle.Union(a, b)), Rectangle.Intersect(a, b));
        a.Intersect(b);
        return R(x, a);
    }

    public static int FloatEdges(int x)
    {
        RectangleF r = new Rectangle(x & 7, 3, 8, 6);
        var a = new RectangleF(r.Location, r.Size);
        if (a != r || !(a == r) || !a.Equals(r)) return 1;
        a.X += 1.5f;
        a.Y -= 1.5f;
        a.Width += 2.75f;
        a.Height -= 3.5f;
        x = Mix(Mix(x, (int)a.Left, (int)a.Top), (int)a.Right, (int)a.Bottom);
        return R(R(R(x, Rectangle.Ceiling(a)), Rectangle.Truncate(a)), Rectangle.Round(a));
    }

    public static int FloatOffsets(int x)
    {
        var p = new PointF(x & 15, 2.5f);
        var s = new SizeF(8.25f, 3);
        var r = RectangleF.FromLTRB(1, 2, 3, 4);
        r.Location = p;
        r.Size = s;
        r.Offset(2, -3);
        r.Offset(p);
        r.Inflate(2.5f, 3);
        r.Inflate(s);
        return B(B(x, r), RectangleF.Inflate(r, -3, 1.25f));
    }

    public static int FloatSet(int x)
    {
        var a = new RectangleF(0.5f, 1, 8, 7);
        var b = new RectangleF(x & 15, 2.25f, 5, 2);
        x = Mix(x, a.Contains(b) ? 2 : 1, a.Contains(b.Location) ? 4 : 3);
        x = Mix(x, a.Contains(b.X, b.Y) ? 1 : 0, a.IntersectsWith(b) ? 3 : 2);
        x = B(B(x, RectangleF.Union(a, b)), RectangleF.Intersect(a, b));
        a.Intersect(b);
        return B(x, a);
    }
}
