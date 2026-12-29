using System.Runtime.CompilerServices;

namespace Source;

public static class Failing
{
    public static int Attempts;
    public static int Number;

#if MODULE
    [ModuleInitializer]
    public static void Begin()
#else
    static Failing()
#endif
    {
        // A retry after a real managed failure would succeed.
        ++Attempts;
#if MODULE
        Number = checked(int.MaxValue + (2 - Attempts));
#else
        Number = 42 / (Attempts - 1);
#endif
    }
}
