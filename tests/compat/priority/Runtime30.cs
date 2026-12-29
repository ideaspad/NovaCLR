using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class Runtime30Cases
{
    private static int calls;

    public static int AllocationBounds(int x)
    {
        int result = 0;
        try { RuntimeHelpers.AllocateTypeAssociatedMemory(null, 1); }
        catch (ArgumentException) { result |= 1; }
        try { RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Runtime30Cases), -1); }
        catch (ArgumentOutOfRangeException) { result |= 2; }
        if (RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Runtime30Cases), 0) != IntPtr.Zero)
            result |= 4;
        return result ^ x;
    }

    public static int WordAccess(int x)
    {
        var first = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Runtime30Cases), 12);
        var second = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(int), 4);
        Marshal.WriteInt32(first, x);
        Marshal.WriteInt32(first, 5, ~x);
        Marshal.WriteInt32(second, x ^ 91);
        GC.Collect();
        if (Marshal.ReadInt32(first) != x || Marshal.ReadInt32(first, 5) != ~x) return 0;
        return Marshal.ReadInt32(second);
    }

    public static int NarrowAccess(int x)
    {
        var address = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Runtime30Cases), 9);
        Marshal.WriteInt16(address, (short)x);
        Marshal.WriteInt16(address, 3, (short)~x);
        int bits = Marshal.ReadInt16(address) + Marshal.ReadInt16(address, 3);
        Marshal.WriteInt16(address, (char)x);
        Marshal.WriteInt16(address, 3, (char)(x ^ 4096));
        bits ^= Marshal.ReadInt16(address) ^ Marshal.ReadInt16(address, 3);
        Marshal.WriteByte(address, (byte)x);
        Marshal.WriteByte(address, 8, (byte)(x ^ 55));
        return bits + Marshal.ReadByte(address) * 11 + Marshal.ReadByte(address, 8);
    }

    public static int WideAccess(int x)
    {
        var address = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Runtime30Cases), 17);
        long high = (long)x << 32;
        Marshal.WriteInt64(address, high);
        Marshal.WriteInt64(address, 9, ~high);
        if (Marshal.ReadInt64(address) != high || Marshal.ReadInt64(address, 9) != ~high) return 0;
        Marshal.WriteIntPtr(address, address);
        Marshal.WriteIntPtr(address, 9, IntPtr.Zero);
        return Marshal.ReadIntPtr(address) == address && Marshal.ReadIntPtr(address, 9) == IntPtr.Zero
            ? x ^ 71 : 0;
    }

    private static int Record(int x)
    {
        calls++;
        return x ^ 73;
    }

    public static int Prepare(int x)
    {
        var target = new Func<int, int>(Record);
        calls = 0;
        RuntimeHelpers.PrepareMethod(target.Method.MethodHandle);
        return calls == 0 ? target(x) + calls : 0;
    }

    public static int PrepareClosed(int x)
    {
        var target = new Func<int, int>(Record);
        RuntimeMethodHandle handle = target.Method.MethodHandle;
        calls = 0;
        RuntimeHelpers.PrepareMethod(handle, null);
        RuntimeHelpers.PrepareMethod(handle);
        return calls == 0 ? target(x) + calls : 0;
    }

    public static int RunModule(int x)
    {
        var module = typeof(Runtime30Cases).Module;
        var handle = module.ModuleHandle;
        calls = x;
        RuntimeHelpers.RunModuleConstructor(handle);
        RuntimeHelpers.RunModuleConstructor(module.ModuleHandle);
        return calls ^ 19;
    }

    public static int InvalidHandles(int x)
    {
        int flags = 0;
        try { RuntimeHelpers.RunModuleConstructor(default); }
        catch (ArgumentException) { flags |= 1; }
        try { RuntimeHelpers.PrepareMethod(default); }
        catch (ArgumentException) { flags |= 2; }
        try { RuntimeHelpers.PrepareMethod(default, null); }
        catch (ArgumentException) { flags |= 4; }
        return x ^ flags;
    }
}
