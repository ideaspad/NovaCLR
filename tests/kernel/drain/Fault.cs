namespace Drain;

public static class Fault
{
    private static int writes;

    public static int ReadOnly(int _) { while (true) { } }

    public static int AfterWrite(int value)
    {
        writes = value;
        while (true) { }
    }

    public static int Read(int _) => writes;
}
