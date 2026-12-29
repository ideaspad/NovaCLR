#nullable disable
using System;
using System.Runtime.InteropServices;

public static class PlatformOverloadCases
{
    public static int BoxedPlatform(int x)
    {
        OSPlatform windows = OSPlatform.Windows;
        OSPlatform none = default;
        if (!windows.Equals((object)OSPlatform.Create("wiNDows"))) return -1;
        if (windows.Equals((object)OSPlatform.Linux)) return -2;
        if (windows.Equals((object)"WINDOWS")) return -3;
        if (none.Equals((object)null)) return -4;
        if (!none.Equals((object)default(OSPlatform))) return -5;
        return x ^ 31;
    }

    public static int CompareObject(int x)
    {
        var value = new Version(1, 2, 3);
        if (value.CompareTo((object)null) != 1) return -1;
        if (value.CompareTo((object)new Version(1, 2, 3)) != 0) return -2;
        if (value.CompareTo((object)new Version(1, 2, 3, 0)) != -1) return -3;
        try
        {
            return value.CompareTo((object)"1.2.3");
        }
        catch (ArgumentException e)
        {
            return e.ParamName == "version" ? x ^ 47 : -4;
        }
    }

    public static int SystemDescription(int x)
    {
        if (OperatingSystem.IsWindows())
        {
            var expected = "Microsoft Windows " + Environment.OSVersion.Version.ToString(3);
            if (RuntimeInformation.OSDescription != expected) return -1;
            if (!object.ReferenceEquals(RuntimeInformation.OSDescription, RuntimeInformation.OSDescription)) return -2;
        }
        return x ^ 59;
    }
}
