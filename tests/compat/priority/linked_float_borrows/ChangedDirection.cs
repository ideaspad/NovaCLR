// Same assembly, method and CLI byref signature, different direction.
public static class FloatKernel
{
    public static int Observe(ref float a, ref double b)
    {
        a = -3f;
        b = -7d;
        return 0;
    }
}
