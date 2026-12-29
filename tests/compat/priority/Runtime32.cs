using System;
using System.Runtime.InteropServices;

public static class Runtime32Cases
{
    public static int GlobalResize(int x)
    {
        IntPtr p = Marshal.AllocHGlobal(8);
        try
        {
            Marshal.WriteInt32(p, x);
            Marshal.WriteInt32(p, 4, ~x);
            p = Marshal.ReAllocHGlobal(p, (IntPtr)24);
            GC.Collect();
            if (Marshal.ReadInt32(p, 4) != ~x) return 0;
            p = Marshal.ReAllocHGlobal(p, (IntPtr)4);
            return Marshal.ReadInt32(p) ^ 41;
        }
        finally { Marshal.FreeHGlobal(p); }
    }

    public static int GlobalSize(int x)
    {
        IntPtr p = Marshal.AllocHGlobal((IntPtr)8);
        Marshal.WriteInt64(p, ((long)x << 32) | 5L);
        long data = Marshal.ReadInt64(p);
        Marshal.FreeHGlobal(p);
        Marshal.FreeHGlobal(IntPtr.Zero);
        return (int)(data >> 32) ^ (int)data;
    }

    public static int TaskResize(int x)
    {
        IntPtr p = Marshal.AllocCoTaskMem(4);
        Marshal.WriteInt32(p, x);
        p = Marshal.ReAllocCoTaskMem(p, 17);
        Marshal.WriteInt32(p, 13, ~x);
        int copy = Marshal.ReadInt32(p) ^ Marshal.ReadInt32(p, 13);
        Marshal.FreeCoTaskMem(p);
        Marshal.FreeCoTaskMem(IntPtr.Zero);
        return copy ^ x;
    }

    public static int TaskFromNull(int x)
    {
        IntPtr p = Marshal.ReAllocCoTaskMem(IntPtr.Zero, 8);
        Marshal.WriteInt32(p, x ^ 17);
        int result = Marshal.ReadInt32(p);
        p = Marshal.ReAllocCoTaskMem(p, 0);
        if (p == IntPtr.Zero) return result;
        Marshal.FreeCoTaskMem(p);
        return 0;
    }

    public static int Unicode(int x)
    {
        string value = x > 0 ? "A\0\ud83d\ude03Z" : "B\0\u4e2d\u03bbY";
        IntPtr p = Marshal.StringToHGlobalUni(value);
        string prefix = Marshal.PtrToStringUni(p);
        string copy = Marshal.PtrToStringUni(p, value.Length);
        Marshal.ZeroFreeGlobalAllocUnicode(p);
        return copy == value && prefix.Length == 1 ? x ^ prefix[0] : 0;
    }

    public static int TaskUnicode(int x)
    {
        IntPtr p = Marshal.StringToCoTaskMemUni("A\u03bbZ");
        Marshal.WriteInt16(p, 2, (short)(x | 1));
        string text = Marshal.PtrToStringUni(p);
        Marshal.ZeroFreeCoTaskMemUnicode(p);
        return text[0] + text[1] + text[2];
    }

    public static int Ansi(int x)
    {
        string value = x < 0 ? "AB\0CD" : "EF\0GH";
        IntPtr p = Marshal.StringToHGlobalAnsi(value);
        string prefix = Marshal.PtrToStringAnsi(p);
        string copy = Marshal.PtrToStringAnsi(p, 5);
        Marshal.ZeroFreeGlobalAllocAnsi(p);
        IntPtr q = Marshal.StringToCoTaskMemAnsi(copy);
        string other = Marshal.PtrToStringAnsi(q);
        Marshal.ZeroFreeCoTaskMemAnsi(q);
        return prefix == other && copy == value ? x ^ prefix[1] : 0;
    }

    public static int Auto(int x)
    {
        string value = x == 0 ? "U\0ni" : "te\0t";
        IntPtr p = Marshal.StringToHGlobalAuto(value);
        string prefix = Marshal.PtrToStringAuto(p);
        Marshal.FreeHGlobal(p);
        IntPtr q = Marshal.StringToCoTaskMemAuto(value);
        string copy = Marshal.PtrToStringAuto(q, 4);
        Marshal.FreeCoTaskMem(q);
        return copy == value ? prefix.Length ^ x : 0;
    }

    public static int Utf8(int x)
    {
        string value = x >= 0 ? "\u03bb\0\ud83d\ude03" : "\u00a3\0\ud83d\ude04";
        IntPtr p = Marshal.StringToCoTaskMemUTF8(value);
        string prefix = Marshal.PtrToStringUTF8(p);
        string copy = Marshal.PtrToStringUTF8(p, 7);
        Marshal.ZeroFreeCoTaskMemUTF8(p);
        return copy == value && prefix.Length == 1 ? x ^ prefix[0] : 0;
    }

    public static int MalformedUtf8(int x)
    {
        IntPtr p = Marshal.AllocCoTaskMem(4);
        Marshal.WriteByte(p, 0, 0xe0);
        Marshal.WriteByte(p, 1, 0xa0);
        Marshal.WriteByte(p, 2, 65);
        Marshal.WriteByte(p, 3, 0);
        string text = Marshal.PtrToStringUTF8(p);
        Marshal.FreeCoTaskMem(p);
        return text == "\ufffdA" ? x ^ 59 : 0;
    }

    public static int BStr(int x)
    {
        string value = x < 0 ? "U\0VV" : "Q\u4e2d\0X";
        IntPtr p = Marshal.StringToBSTR(value);
        int length = Marshal.ReadInt32(p, -4);
        string copy = Marshal.PtrToStringBSTR(p);
        Marshal.FreeBSTR(p);
        IntPtr q = Marshal.StringToBSTR(copy);
        string prefix = Marshal.PtrToStringUni(q);
        Marshal.ZeroFreeBSTR(q);
        return copy == value ? (length * 10 + prefix.Length) ^ x : 0;
    }

    public static int NullStrings(int x)
    {
        if (Marshal.StringToBSTR(null) != IntPtr.Zero || Marshal.StringToHGlobalUni(null) != IntPtr.Zero)
            return 0;
        if (Marshal.PtrToStringUTF8(IntPtr.Zero) != null || Marshal.PtrToStringAuto(IntPtr.Zero) != null)
            return 1;
        int flags = 0;
        try { Marshal.PtrToStringUni(IntPtr.Zero, 0); }
        catch (ArgumentNullException) { flags |= 1; }
        try { Marshal.PtrToStringBSTR(IntPtr.Zero); }
        catch (ArgumentNullException) { flags |= 2; }
        IntPtr p = Marshal.StringToCoTaskMemUTF8("");
        try { Marshal.PtrToStringUTF8(p, -1); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        Marshal.FreeCoTaskMem(p);
        return x ^ flags;
    }

    public static int ErrorSlots(int x)
    {
        Marshal.SetLastPInvokeError(x);
        Marshal.SetLastSystemError(~x);
        int current = Marshal.GetLastSystemError();
        int cached = Marshal.GetLastPInvokeError();
        int alias = Marshal.GetLastWin32Error();
        Marshal.SetLastPInvokeError(0);
        Marshal.SetLastSystemError(0);
        return current == ~x && cached == x && alias == x ? 71 ^ x : 0;
    }
}
