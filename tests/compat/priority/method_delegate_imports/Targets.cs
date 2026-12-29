namespace Shared;

public class Reader
{
    private readonly int mask;
#if EAST
    public static int Read(int value) => value ^ 19;
    public virtual int Apply(int value) => value ^ 27;
    public int Fixed(int value) => value ^ 33 ^ mask;
#else
    public static int Read(int value) => value ^ 43;
    public virtual int Apply(int value) => value ^ 51;
    public int Fixed(int value) => value ^ 57 ^ mask;
#endif
    public Reader() {}
    public Reader(int seed) => mask = seed;
}

public sealed class Derived : Reader
{
#if EAST
    public override int Apply(int value) => value ^ 65;
#else
    public override int Apply(int value) => value ^ 73;
#endif
}
