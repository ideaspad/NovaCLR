using System.Runtime.CompilerServices;

namespace Linked;

public static class ModuleBootstrap
{
    [ModuleInitializer]
    public static void Start()
    {
#if FAIL_MODULE
        LeafInit.Read(int.MaxValue);
#else
        LeafInit.Read(2);
#endif
    }
}

public static class ModuleTarget
{
    private static readonly int Value;
    static ModuleTarget() => Value = 7;
    public static int Read(int x) => Value + x;
}

public static class OtherEntry
{
    public static int Read(int x) => x - 1;
}
