// Keep the outer wrapper in its own image. The dependency registry must
// resolve the inherited MemberRefs inside ChainCaller, after the first call.
public static class NestedEntry
{
    public static int FixedEcho(int x) => GenericEntry.FixedEcho(x);
    public static int FixedPair(int x) => GenericEntry.FixedPair(x);
    public static int Reordered(int x) => GenericEntry.Reordered(x);
    public static int ReorderedPair(int x) => GenericEntry.ReorderedPair(x);
    public static int Nearest(int x) => GenericEntry.Nearest(x);
    public static int ErasedStep(int x) => GenericEntry.ErasedStep(x);
    public static int ErasedMethod(int x) => GenericEntry.ErasedMethod(x);
    public static int Composite(int x) => GenericEntry.Composite(x);
    public static int Combined(int x) =>
        unchecked(GenericEntry.ErasedMethod(x) + GenericEntry.ReorderedPair(x) + GenericEntry.FixedEcho(x));
}
