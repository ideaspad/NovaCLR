#if WRONG_VERSION
[assembly: System.Reflection.AssemblyVersion("2.0.0.0")]
#endif

namespace Upstream;

public static class Counter
{
#if SPIN
    public static int Scale(int value) { while (true) { } }
#elif UNSUPPORTED_BODY
    // At IL_0001 R2 cannot construct the required framework object.
    public static int Scale(int value) => value + new object().GetHashCode();
#elif BACK_REFERENCE
    // The reference path returns to Calls.Offset, not Calls.Remote.
    public static int Scale(int value) => Sample.Calls.Offset(value) * 3 - 14;
#elif MOVED
    public static int Scale(int value) => value * 3 - 2;
#else
    public static int Scale(int value) => value * 3 - 1;
#endif
}
