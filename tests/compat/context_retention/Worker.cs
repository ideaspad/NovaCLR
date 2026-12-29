namespace Tools;

public static class Entry
{
#if ALTERNATE
    private static int cursor = 73;
#else
    private static int cursor = 19;
#endif

    public static int Checked(int value) => checked(value + 1);

    public static int Walk(int value) => value == 0 ? 1 : 1 + Walk(value - 1);

    public static int Identify(int value)
    {
        var image = System.Reflection.Assembly.GetExecutingAssembly();
        var context = System.Runtime.Loader.AssemblyLoadContext.GetLoadContext(image)!;
        int flags = context.IsCollectible ? 1 : 0;
        if (image.IsCollectible) flags |= 2;
        if (context != System.Runtime.Loader.AssemblyLoadContext.Default) flags |= 4;
        if (context.Name == "alpha") flags |= 8;
        return value ^ flags;
    }

    public static int Next(int value) => value ^ ++cursor;
    public static int Peek(int value) => value ^ cursor;
    public static int Incompatible(bool value) => value ? 1 : 0;
    public static int Combine(int left, int right) => unchecked(left + right) ^ cursor;
}

public static class Transform
{
#if ALTERNATE
    public static int Mix(int value) => value ^ 73;
#else
    public static int Mix(int value) => value ^ 19;
#endif
}
