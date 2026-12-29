namespace Borrow;

public static class FloatBridge
{
    public static float Edit(ref float cell, out float old, in float view) =>
        FloatLeaf.Edit(ref cell, out old, in view);

    public static double Edit(ref double cell, out double old, in double view) =>
        FloatLeaf.Edit(ref cell, out old, in view);

    public static double Mixed(ref float x, ref double y, out double prior, ref readonly float view) =>
        FloatLeaf.Mixed(ref x, ref y, out prior, in view);

    public static void Overlap(ref double x) => FloatLeaf.Overlap(ref x, ref x);

    public static double Owned(float x, double y)
    {
        float cell = x * 2;
        double a = FloatLeaf.Edit(ref y, out double previous, in y);
        float b = FloatLeaf.Edit(ref cell, out float saved, in cell);
        return (a + b) + (cell - y) + (saved + previous);
    }

    public static void Assign(ref float cell, float value) => FloatLeaf.Assign(ref cell, value);
    public static void Assign(ref double cell, double value) => FloatLeaf.Assign(ref cell, value);
    public static float Read(in float cell) => FloatLeaf.Read(in cell);
    public static double Read(in double cell) => FloatLeaf.Read(in cell);
}
