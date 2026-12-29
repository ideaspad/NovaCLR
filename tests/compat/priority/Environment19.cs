#nullable disable
using System;
using System.Runtime.InteropServices;

public static class OSPlatformCases
{
    public static int Platforms(int x)
    {
        if (OSPlatform.Windows != OSPlatform.Create("Windows")) return -1;
        if (OSPlatform.FreeBSD != OSPlatform.Create("freebsd")) return -2;
        if (OSPlatform.OSX != OSPlatform.Create("osx")) return -3;
        if (OSPlatform.Linux != OSPlatform.Create("Linux")) return -4;
        if (OSPlatform.Windows == OSPlatform.Create(" WINDOWS")) return -5;
        if (OSPlatform.OSX == OSPlatform.Create("macOS")) return -6;
        if (OSPlatform.Create(" ") == OSPlatform.Create("  ")) return -7;
        return x ^ 13;
    }

    public static int Recognition(int x)
    {
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows) != OperatingSystem.IsWindows()) return -1;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.FreeBSD) != OperatingSystem.IsFreeBSD()) return -2;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Linux) != OperatingSystem.IsLinux()) return -3;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.OSX) != OperatingSystem.IsMacOS()) return -4;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Create("BrOwSeR")) != OperatingSystem.IsBrowser()) return -5;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Create("WASI")) != OperatingSystem.IsWasi()) return -6;
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Create("unknown-platform"))) return -7;
        return x ^ 17;
    }

    public static int ValueSemantics(int x)
    {
        var value = OSPlatform.Create(x < 0 ? "Äbc" : "Σβ");
        var same = OSPlatform.Create(x < 0 ? "äBC" : "σΒ");
        var copy = value;
        if (!value.Equals(same) || copy != same || value.GetHashCode() != same.GetHashCode()) return -1;
        if (value.ToString() != (x < 0 ? "Äbc" : "Σβ")) return -2;
        value = OSPlatform.Windows;
        if (value.Equals(copy) || value.ToString() != "WINDOWS") return -3;
        if (OSPlatform.Linux.ToString() != "LINUX" || OSPlatform.OSX.ToString() != "OSX" ||
            OSPlatform.FreeBSD.ToString() != "FREEBSD") return -4;
        return x ^ 31;
    }

    public static int Empty(int x)
    {
        OSPlatform platform = default;
        if (platform != default || !platform.Equals(default(OSPlatform))) return -1;
        if (platform.ToString() != "" || platform.GetHashCode() != 0) return -2;
        if (platform == OSPlatform.Create(" ")) return -3;
        try { RuntimeInformation.IsOSPlatform(platform); }
        catch (ArgumentNullException e) { if (e.ParamName == "platform") x ^= 1; }
        try { OSPlatform.Create(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "osPlatform") x ^= 2; }
        try { OSPlatform.Create(""); }
        catch (ArgumentException e) { if (e.ParamName == "osPlatform") x ^= 4; }
        return x;
    }
}
