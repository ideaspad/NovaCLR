using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class NegativeCases
{
    public static int Foreign(int x)
    {
        RuntimeHelpers.RunModuleConstructor(typeof(int).Module.ModuleHandle);
        return x;
    }

    public static int Bounds(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(NegativeCases), 8);
        return Marshal.ReadInt32(p, 5);
    }

    public static int Limit(int x)
    {
        RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(NegativeCases), int.MaxValue);
        return x;
    }

    public static int Empty(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(NegativeCases), 0);
        Marshal.WriteByte(p, 1);
        return x;
    }

    public static int Underflow(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(NegativeCases), 4);
        return Marshal.ReadByte(p, -1);
    }

    public static int Unknown(int x)
    {
        return Marshal.ReadInt32(IntPtr.Zero);
    }
}
