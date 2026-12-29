#nullable disable
using System;

public static class Entry
{
    public static int Guards(int x)
    {
        int mask = 0;
        if (OperatingSystem.IsWindows()) mask |= 1 << 0;
        if (OperatingSystem.IsLinux()) mask |= 1 << 1;
        if (OperatingSystem.IsMacOS()) mask |= 1 << 2;
        if (OperatingSystem.IsFreeBSD()) mask |= 1 << 3;
        if (OperatingSystem.IsAndroid()) mask |= 1 << 4;
        if (OperatingSystem.IsIOS()) mask |= 1 << 5;
        if (OperatingSystem.IsTvOS()) mask |= 1 << 6;
        if (OperatingSystem.IsWatchOS()) mask |= 1 << 7;
        if (OperatingSystem.IsBrowser()) mask |= 1 << 8;
        if (OperatingSystem.IsWasi()) mask |= 1 << 9;
        if (OperatingSystem.IsMacCatalyst()) mask |= 1 << 10;
        return (x & 1023) ^ (mask << 10) ^ (mask * 37);
    }

    public static int PlatformMatch(int x)
    {
        string dynamicWin = string.Concat("WIN", "dows");
        string dynamicTail = string.Concat("windo", "wS");
        int mask = 0;
        if (OperatingSystem.IsOSPlatform("WINDOWS")) mask |= 1 << 0;
        if (OperatingSystem.IsOSPlatform("windows")) mask |= 1 << 1;
        if (OperatingSystem.IsOSPlatform("WiNdOwS")) mask |= 1 << 2;
        if (OperatingSystem.IsOSPlatform(dynamicWin)) mask |= 1 << 3;
        if (OperatingSystem.IsOSPlatform(dynamicTail)) mask |= 1 << 4;
        if (OperatingSystem.IsOSPlatform("Linux")) mask |= 1 << 5;
        if (OperatingSystem.IsOSPlatform("OSX")) mask |= 1 << 6;
        if (OperatingSystem.IsOSPlatform("FreeBSD")) mask |= 1 << 7;
        if (OperatingSystem.IsOSPlatform("Browser")) mask |= 1 << 8;
        if (OperatingSystem.IsOSPlatform("")) mask |= 1 << 9;
        if (OperatingSystem.IsOSPlatform("WINDOW")) mask |= 1 << 10;
        if (OperatingSystem.IsOSPlatform("WINDOWS ")) mask |= 1 << 11;
        if (OperatingSystem.IsOSPlatform("W\u0130NDOWS")) mask |= 1 << 12;
        if (OperatingSystem.IsOSPlatform("WIND\u00dcWS")) mask |= 1 << 13;
        if (OperatingSystem.IsOSPlatform("WINDOW\u0130")) mask |= 1 << 14;
        if (OperatingSystem.IsOSPlatform("WINDOWX")) mask |= 1 << 15;
        if (OperatingSystem.IsOSPlatform("WINDOXS")) mask |= 1 << 16;
        if (OperatingSystem.IsOSPlatform("WIXDOWS")) mask |= 1 << 17;
        return (x & 255) ^ (mask << 8) ^ (mask * 13);
    }

    public static int PlatformNull(int x)
    {
        int code = 0;
        try
        {
            if (OperatingSystem.IsOSPlatform(null)) return -100;
            return -101;
        }
        catch (ArgumentNullException e)
        {
            if (e.ParamName == "platform") code |= 1;
            if (e.HResult == unchecked((int)0x80004003)) code |= 2;
            if (e.Message != null && e.Message.Length > 0) code |= 4;
        }
        if (OperatingSystem.IsOSPlatform("WinDoWs")) code |= 8;
        if (OperatingSystem.IsWindows()) code |= 16;
        if (!OperatingSystem.IsLinux()) code |= 32;
        return (x & 63) ^ (code << 6) ^ (code * 17);
    }

    public static int RepeatedAndGc(int x)
    {
        int acc = x & 0xffff;
        for (int i = 0; i < 6; ++i)
        {
            string s = (i & 1) == 0 ? string.Concat("Win", "DOWS") : string.Concat("Lin", "ux");
            bool m = OperatingSystem.IsOSPlatform(s);
            bool w = OperatingSystem.IsWindows();
            bool l = OperatingSystem.IsLinux();
            bool o = OperatingSystem.IsMacOS();
            if (m != ((i & 1) == 0 && w)) return -200 - i;
            if (l || o) return -300 - i;
            acc = (acc * 31) ^ (m ? 7 : 3) ^ (w ? 11 : 5);
        }
        return acc;
    }
}

public static class FaultEntry
{
    public static int UncaughtNull(int x)
    {
        if (x == 0) return OperatingSystem.IsOSPlatform("WiNdOwS") ? 1 : 0;
        return OperatingSystem.IsOSPlatform(null) ? 2 : 3;
    }
}

public static class Program
{
    private static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };

    private static void Emit(string name, Func<int, int> fn)
    {
        Console.Write("Entry\t");
        Console.Write(name);
        foreach (int x in Inputs)
        {
            Console.Write('\t');
            Console.Write(fn(x));
        }
        Console.WriteLine();
    }

    public static int Main()
    {
        Emit("Guards", Entry.Guards);
        Emit("PlatformMatch", Entry.PlatformMatch);
        Emit("PlatformNull", Entry.PlatformNull);
        Emit("RepeatedAndGc", Entry.RepeatedAndGc);
        return 0;
    }
}
