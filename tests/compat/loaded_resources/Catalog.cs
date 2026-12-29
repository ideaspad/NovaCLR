namespace Loaded;

public static class Catalog
{
#if !ALTERNATE
    // Include a reference unique to this image without requiring console I/O.
    public static int Index(ConsoleColor color) => (int)color;
#endif

    public static int Read(int value)
    {
#if ALTERNATE
        return value ^ 73;
#else
        return value ^ 19;
#endif
    }
}
