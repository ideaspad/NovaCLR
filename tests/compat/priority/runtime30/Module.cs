using System;
using System.Runtime.CompilerServices;
public static class InitCases
{
    private static int count;
    [ModuleInitializer]
    internal static void Initialize()
    {
        count++;
        RuntimeHelpers.RunModuleConstructor(typeof(InitCases).Module.ModuleHandle);
    }

    public static int Once(int x)
    {
        RuntimeHelpers.RunModuleConstructor(typeof(InitCases).Module.ModuleHandle);
        RuntimeHelpers.RunModuleConstructor(typeof(InitCases).Module.ModuleHandle);
        return count ^ x;
    }
}
