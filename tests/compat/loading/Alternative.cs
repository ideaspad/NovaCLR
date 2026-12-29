namespace Example;

// A distinct TypeDef before Outer ensures that the same type name in
// the two contexts cannot be resolved using a process-wide row number.
public class OnlyInAlternative
{
    public static int Offset(int x) => x + 11;
}

public class Outer
{
    public class Inner { }
    public static int Apply(int x) => OnlyInAlternative.Offset(x);
    public static int Indirect(int x) => RequiresInit.Read(x);
}

public static class RequiresInit
{
    public static int Sentinel;
    static RequiresInit() => Sentinel = 1;
    public static int Read(int x) => x;
}
