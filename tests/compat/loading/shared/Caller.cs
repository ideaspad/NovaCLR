namespace Cycle;

// Same assembly name, version and type as the provider's LoopA, different body.
public static class LoopA
{
    public static int Bump(int value) => value + 101;
    public static int Run(int value) => LoopB.Run(value);
}
