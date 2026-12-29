using Microsoft.Win32.SafeHandles;
using System;
using System.Runtime.InteropServices;

public static class Referents32Cases
{
    private static int State(SafeHandle h)
    {
        int result = h.IsInvalid ? 1 : 0;
        if (!h.IsClosed) result |= 2;
        if (h.DangerousGetHandle() == 0) result |= 4;
        if (h.DangerousGetHandle() == -1) result |= 8;
        GC.Collect();
        h.Dispose();
        if (h.IsClosed) result |= 16;
        if (h.IsInvalid) result |= 32;
        h.Close();
        return result;
    }

    public static int FileDefault(int x)
    {
        var h = new SafeFileHandle();
        int result = h.IsInvalid ? 64 : 0;
        try { if (!h.IsAsync) result |= 128; }
        catch (System.IO.IOException) { result |= 256; }
        return x ^ State(h) ^ result;
    }

    public static int WaitDefault(int x)
    {
        var h = new SafeWaitHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int PipeDefault(int x)
    {
        var h = new SafePipeHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int ProcessDefault(int x)
    {
        var h = new SafeProcessHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int RegistryDefault(int x)
    {
        var h = new SafeRegistryHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int MemoryMappedFileDefault(int x)
    {
        var h = new SafeMemoryMappedFileHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int MemoryMappedViewDefault(int x)
    {
        var h = new SafeMemoryMappedViewHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int AccessTokenDefault(int x)
    {
        var h = new SafeAccessTokenHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int NCryptKeyDefault(int x)
    {
        var h = new SafeNCryptKeyHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int NCryptProviderDefault(int x)
    {
        var h = new SafeNCryptProviderHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int NCryptSecretDefault(int x)
    {
        var h = new SafeNCryptSecretHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int X509ChainDefault(int x)
    {
        var h = new SafeX509ChainHandle();
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int FileBorrowed(int x)
    {
        var h = new SafeFileHandle((x & 1) == 0 ? -1 : 0, false);
        int result = h.IsInvalid ? 64 : 0;
        try { if (!h.IsAsync) result |= 128; }
        catch (System.IO.IOException) { result |= 256; }
        return x ^ State(h) ^ result;
    }

    public static int WaitBorrowed(int x)
    {
        var h = new SafeWaitHandle((x & 1) == 0 ? -1 : 0, false);
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int PipeBorrowed(int x)
    {
        var h = new SafePipeHandle((x & 1) == 0 ? -1 : 0, false);
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int ProcessBorrowed(int x)
    {
        var h = new SafeProcessHandle((x & 1) == 0 ? -1 : 0, false);
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int RegistryBorrowed(int x)
    {
        var h = new SafeRegistryHandle((x & 1) == 0 ? -1 : 0, false);
        int result = h.IsInvalid ? 64 : 0;
        return x ^ State(h) ^ result;
    }

    public static int Tokens(int x)
    {
        var a = SafeAccessTokenHandle.InvalidHandle;
        var b = SafeAccessTokenHandle.InvalidHandle;
        var c = new SafeAccessTokenHandle(-1);
        if (a != b) x ^= 128;
        return x ^ State(a) ^ (State(b) << 6) ^ (State(c) << 12);
    }

    public static int ReferenceCount(int x)
    {
        var h = new SafeWaitHandle(-33, false);
        bool held = false;
        h.DangerousAddRef(ref held);
        if (held && !h.IsInvalid && !h.IsClosed) x ^= 1;
        h.Dispose();
        GC.Collect();
        if (!h.IsClosed && h.DangerousGetHandle() == -33) x ^= 2;
        h.DangerousRelease();
        if (h.IsClosed && h.DangerousGetHandle() == -33) x ^= 4;
        held = false;
        try { h.DangerousAddRef(ref held); }
        catch (ObjectDisposedException) { if (!held) x ^= 8; }
        return x;
    }

    public static int Alias(int x)
    {
        var h = new SafeWaitHandle(-37, false);
        SafeHandle alias = h;
        alias.SetHandleAsInvalid();
        if (h.IsClosed && !h.IsInvalid) x ^= 1;
        h.Close();
        if (h.DangerousGetHandle() == -37) x ^= 2;
        return x;
    }

    private static int released;

    private sealed class SafeMinus : SafeHandleMinusOneIsInvalid
    {
        internal SafeMinus(int value) : base(true) => SetHandle(value);
        internal bool DeclaredInvalid() => base.IsInvalid;
        internal void DisposeCore(bool disposing) => base.Dispose(disposing);
        protected override bool ReleaseHandle()
        {
            ++released;
            return true;
        }
    }

    public static int SafeMinusCore(int x)
    {
        released = 0;
        var h = new SafeMinus(x);
        if (h.DeclaredInvalid()) x ^= 1;
        h.DisposeCore((x & 2) == 0);
        if (h.IsClosed) x ^= 4;
        h.DisposeCore(true);
        if (released == 1) x ^= 8;
        return x;
    }

    private sealed class SafeZero : SafeHandleZeroOrMinusOneIsInvalid
    {
        internal SafeZero(int value) : base(true) => SetHandle(value);
        internal bool DeclaredInvalid() => base.IsInvalid;
        internal void DisposeCore(bool disposing) => base.Dispose(disposing);
        protected override bool ReleaseHandle()
        {
            ++released;
            return true;
        }
    }

    public static int SafeZeroCore(int x)
    {
        released = 0;
        var h = new SafeZero(x);
        if (h.DeclaredInvalid()) x ^= 1;
        h.DisposeCore((x & 2) == 0);
        if (h.IsClosed) x ^= 4;
        h.DisposeCore(true);
        if (released == 1) x ^= 8;
        return x;
    }

    private sealed class CriticalMinus : CriticalHandleMinusOneIsInvalid
    {
        internal CriticalMinus(int value) : base() => SetHandle(value);
        internal bool DeclaredInvalid() => base.IsInvalid;
        internal void DisposeCore(bool disposing) => base.Dispose(disposing);
        protected override bool ReleaseHandle()
        {
            ++released;
            return true;
        }
    }

    public static int CriticalMinusCore(int x)
    {
        released = 0;
        var h = new CriticalMinus(x);
        if (h.DeclaredInvalid()) x ^= 1;
        h.DisposeCore((x & 2) == 0);
        if (h.IsClosed) x ^= 4;
        h.DisposeCore(true);
        if (released == 1) x ^= 8;
        return x;
    }

    private sealed class CriticalZero : CriticalHandleZeroOrMinusOneIsInvalid
    {
        internal CriticalZero(int value) : base() => SetHandle(value);
        internal bool DeclaredInvalid() => base.IsInvalid;
        internal void DisposeCore(bool disposing) => base.Dispose(disposing);
        protected override bool ReleaseHandle()
        {
            ++released;
            return true;
        }
    }

    public static int CriticalZeroCore(int x)
    {
        released = 0;
        var h = new CriticalZero(x);
        if (h.DeclaredInvalid()) x ^= 1;
        h.DisposeCore((x & 2) == 0);
        if (h.IsClosed) x ^= 4;
        h.DisposeCore(true);
        if (released == 1) x ^= 8;
        return x;
    }
}
