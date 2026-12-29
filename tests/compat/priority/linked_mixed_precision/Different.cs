// Same assembly identity and method names. Only the signatures differ.
public static class MixedKernel
{
    public static int AsInt(int key, ulong wide, float single, double precise) => key;

    public static float AsSingle(int key, long wide, double single, float precise) => precise;

    public static float AsDouble(int key, long wide, float single, double precise) => single;
}
