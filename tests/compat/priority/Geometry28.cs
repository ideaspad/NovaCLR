using System;
using System.Drawing;

public static class Geometry28Cases
{
    private static int Mix(int x, string text)
    {
        for (int i = 0; i < text.Length; ++i) x = unchecked(x * 31 + text[i]);
        return x;
    }

    public static int Points(int x)
    {
        var p = new Point(x, -1);
        var f = new PointF((x & 7) - 2.5f, -0.0f);
        return Mix(Mix(x, p.ToString()), f.ToString());
    }

    public static int Sizes(int x)
    {
        var s = new Size(-42, x);
        var f = new SizeF(0.000001f, 1e9f);
        return Mix(Mix(x, s.ToString()), f.ToString());
    }

    public static int Rectangles(int x)
    {
        var r = new Rectangle(x, -4, 2, 3);
        var f = new RectangleF(-1, 2.75f, 1e8f, -9.5f);
        return Mix(Mix(x, r.ToString()), f.ToString());
    }

    public static int Nonfinite(int x)
    {
        var r = new RectangleF(float.NaN, float.PositiveInfinity, float.NegativeInfinity, -0f);
        return Mix(x, r.ToString());
    }

    public static int Snapshot(int x)
    {
        var p = new Point(x, 8);
        object box = p;
        p.X = x + 1;
        if (p.Equals(box)) return 1;
        if (!(box is Point) || box is Size) return 2;
        var copy = (Point)box;
        return copy.X + copy.Y;
    }

    public static int WrongType(int x)
    {
        object box = new Size(x, 1);
        try { return ((Point)box).X; }
        catch (InvalidCastException) { return x ^ 7; }
    }

    public static int EqualsPoints(int x)
    {
        var a = new Point(x, 3);
        var b = new PointF(1.25f, 0);
        if (!a.Equals((object)a) || a.Equals((object)b) || a.Equals(null)) return 1;
        if (!b.Equals((object)new PointF(1.25f, -0f)) || b.Equals((object)a)) return 2;
        return x;
    }

    public static int EqualsSizes(int x)
    {
        var a = new Size(x, 0);
        var b = new SizeF(1f, 5.5f);
        if (!a.Equals((object)a) || a.Equals((object)b)) return 1;
        if (!b.Equals((object)b) || b.Equals((object)a)) return 2;
        return x;
    }

    public static int EqualsRects(int x)
    {
        var a = new Rectangle(x, 1, 2, 3);
        var b = new RectangleF(1, -2, 3, 4.25f);
        if (!a.Equals((object)a) || a.Equals((object)b)) return 1;
        if (!b.Equals((object)b) || b.Equals((object)a)) return 2;
        return x;
    }

    public static int ObjectEquality(int x)
    {
        object a = new Point(x, 1);
        object b = new Point(x, 1);
        object c = new Size(x, 1);
        return object.Equals(a, b) && !object.Equals(a, c) ? x : 1;
    }

    // Process-specific hash values are not comparable across runtimes.
    public static int IntHashes(int x)
    {
        var p = new Point(x, 0);
        var s = new Size(x, 3);
        var r = new Rectangle(p, s);
        if (p.GetHashCode() != new Point(x, 0).GetHashCode()) return 1;
        if (s.GetHashCode() != new Size(x, 3).GetHashCode()) return 2;
        return r.GetHashCode() == new Rectangle(x, 0, x, 3).GetHashCode() ? x : 3;
    }

    public static int FloatHashes(int x)
    {
        var p = new PointF(x, -0.0f);
        var s = new SizeF(-0.0f, 3);
        var r = new RectangleF(p, s);
        if (p.GetHashCode() != new PointF(x, 0).GetHashCode()) return 1;
        if (s.GetHashCode() != new SizeF(0, 3).GetHashCode()) return 2;
        return r.GetHashCode() == new RectangleF(x, 0, 0, 3).GetHashCode() ? x : 3;
    }

    public static int ColorBoxes(int x)
    {
        var color = Color.FromArgb(x);
        object box = color;
        if (!color.Equals(box) || color.Equals((object)new Point(x, 0))) return 1;
        if (!(box is Color)) return 2;
        return ((Color)box).ToArgb();
    }

    public static int NamedColors(int x)
    {
        var a = Color.FromName("custom");
        var b = Color.FromName("cus" + "tom");
        if (!a.Equals((object)b) || a.GetHashCode() != b.GetHashCode()) return 1;
        if (Color.Red.Equals((object)Color.FromArgb(Color.Red.ToArgb()))) return 2;
        return object.Equals(a, b) ? x : 3;
    }

    public static int UnionNan(int x)
    {
        var q = RectangleF.Union(new RectangleF(1, 1, 4, 4), new RectangleF(float.NaN, 2, 1, 2));
        return float.IsNaN(q.X) ? x + 1 : x;
    }

    public static int UnionNanSize(int x)
    {
        var q = RectangleF.Union(new RectangleF(1, 1, 4, 4), new RectangleF(2, 2, float.NaN, 2));
        return float.IsNaN(q.Width) ? x + 1 : x;
    }

    public static int IntersectNan(int x)
    {
        var q = RectangleF.Intersect(new RectangleF(1, 1, 4, 4), new RectangleF(float.NaN, 2, 1, 2));
        return q.IsEmpty ? x + 1 : x;
    }

    public static int SignedZero(int x)
    {
        var q = RectangleF.Union(new RectangleF(0f, 1, 4, 4), new RectangleF(-0f, 2, 1, 2));
        return BitConverter.SingleToInt32Bits(q.X) ^ x;
    }

    public static int IntersectZero(int x)
    {
        var q = RectangleF.Intersect(new RectangleF(-0f, 1, 4, 4), new RectangleF(0f, 2, 1, 2));
        return BitConverter.SingleToInt32Bits(q.X) ^ x;
    }

    public static int InflateOverflow(int x)
    {
        var r = new RectangleF(0, 0, -float.MaxValue, 2);
        r.Inflate(float.MaxValue, 1);
        return float.IsInfinity(r.Width) ? x + 1 : x;
    }

    public static int NanPointEquals(int x)
    {
        var p = new PointF(float.NaN, 0);
        return x ^ (p.Equals(p) ? 1 : 0) ^ (p.Equals((object)p) ? 2 : 0)
            ^ (object.Equals((object)p, (object)p) ? 4 : 0);
    }

    public static int BoxString(int x)
    {
        var p = new Point(x, 1);
        object a = p;
        return a.ToString() == p.ToString() ? x + 1 : x;
    }

    public static int BoxHash(int x)
    {
        var p = new Point(x, 1);
        object a = p;
        return a.GetHashCode() == p.GetHashCode() ? x + 1 : x;
    }

    public static int BoxEquals(int x)
    {
        object a = new Point(x, 1);
        object b = new Point(x, 1);
        return a.Equals(b) ? x + 1 : x;
    }

    public static int EmptyBox(int x)
    {
        object a = new Point();
        object b = new Size();
        return x ^ (a.Equals(b) ? 1 : 0) ^ ((Point)a==Point.Empty ? 2 : 0) ^ (a is Size ? 4 : 0);
    }
}
