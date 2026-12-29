namespace Borrow;

public static class FloatLeaf
{
    public static float Edit(ref float cell, out float old, in float view)
    {
        old = cell;
        cell = cell * 3 + 0.25f;
        return view;
    }

    public static double Edit(ref double cell, out double old, in double view)
    {
        old = cell;
        cell = cell * 5 - 0.125;
        return view;
    }

    public static double Mixed(ref float x, ref double y, out double prior, ref readonly float view)
    {
        prior = y;
        x += 0.25f;
        y = y * 3 + view;
        return y - prior;
    }

    public static void Overlap(ref double left, ref double right)
    {
        left += 0.75;
        right *= 2;
    }

    public static void Assign(ref float cell, float value) => cell = value;
    public static void Assign(ref double cell, double value) => cell = value;
    public static float Read(in float cell) => cell;
    public static double Read(in double cell) => cell;
}
