using System.Runtime.CompilerServices;

namespace Transit;

public static class Middle
{
    public static int Value;
#if MODULE
    [ModuleInitializer]
    public static void Start()
#else
    static Middle()
#endif
    {
        Value = Source.Failing.Number;
    }
}
