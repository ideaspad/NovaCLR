#nullable disable
#pragma warning disable CS0618
using System;
using System.Runtime.InteropServices;

public static class EnvironmentCases
{
    public static int ContextData(int x)
    {
        const string key = "NovaCLR.Tests.AppContext.Value";
        var domain = AppDomain.CurrentDomain;
        AppContext.SetData(key, "first");
        if ((string)domain.GetData(key) != "first") return -1;
        domain.SetData(key, "second");
        if ((string)AppContext.GetData(key) != "second") return -2;
        AppContext.SetData(key, null);
        if (domain.GetData(key) != null) return -3;
        AppContext.SetData("APP_CONTEXT_BASE_DIRECTORY", "vfs://app/");
        if (AppContext.BaseDirectory != "vfs://app/" || domain.BaseDirectory != AppContext.BaseDirectory) return -4;
        AppContext.SetData("APP_CONTEXT_BASE_DIRECTORY", null);
        return AppContext.TargetFrameworkName == domain.SetupInformation.TargetFrameworkName ? x ^ 7 : -5;
    }

    public static int MissingKey(int x)
    {
        try { AppContext.GetData(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") x ^= 1; }
        try { AppContext.SetData(null, "unused"); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") x ^= 2; }
        return x;
    }

    public static int Switches(int x)
    {
        const string key = "NovaCLR.Tests.AppContext.Flag";
        const string fromData = "NovaCLR.Tests.AppContext.Parsed";
        bool enabled = true;
        if (AppContext.TryGetSwitch("NovaCLR.Tests.AppContext.Unknown", out enabled) || enabled) return -1;
        AppContext.SetData(fromData, "True");
        if (!AppContext.TryGetSwitch(fromData, out enabled) || !enabled) return -2;
        AppContext.SetData(fromData, null);
        AppContext.SetSwitch(key, x < 1);
        if (!AppContext.TryGetSwitch(key, out enabled) || enabled != (x < 1)) return -3;
        try { AppContext.TryGetSwitch(null, out enabled); }
        catch (ArgumentNullException e) { if (e.ParamName == "switchName") x ^= 1; }
        try { AppContext.TryGetSwitch("", out enabled); }
        catch (ArgumentException e) { if (e.ParamName == "switchName") x ^= 2; }
        return x;
    }

    public static int Shape(int x)
    {
        bool windows = OperatingSystem.IsWindows();
        if (OperatingSystem.IsOSPlatform("wInDoWs") != windows) return -1;
        if (OperatingSystem.IsBrowser() != OperatingSystem.IsOSPlatform("browser")) return -2;
        if (OperatingSystem.IsLinux() != OperatingSystem.IsOSPlatform("Linux")) return -3;
        if (OperatingSystem.IsAndroid() || OperatingSystem.IsIOS() || OperatingSystem.IsMacOS()) return -4;
        if (Environment.NewLine != (windows ? "\r\n" : "\n")) return -5;
        if (Environment.Is64BitProcess != (IntPtr.Size == 8)) return -6;
        if (Environment.Is64BitProcess && !Environment.Is64BitOperatingSystem) return -7;
        int page = Environment.SystemPageSize;
        if (page <= 0 || (page & (page - 1)) != 0) return -8;
        if (Environment.HasShutdownStarted || Environment.CurrentManagedThreadId != AppDomain.GetCurrentThreadId()) return -9;
        if (windows && Environment.ProcessId <= 0) return -10;
        long before = Environment.TickCount64;
        int low = Environment.TickCount;
        long after = Environment.TickCount64;
        if (after < before || (uint)(low - (int)before) > (uint)(after - before)) return -11;
        return x ^ 13;
    }

    public static int Machine(int x)
    {
        if (OperatingSystem.IsWindows())
        {
            if (RuntimeInformation.ProcessArchitecture != (Environment.Is64BitProcess ? Architecture.X64 : Architecture.X86))
                return -1;
            if (RuntimeInformation.OSArchitecture != (Environment.Is64BitOperatingSystem ? Architecture.X64 : Architecture.X86))
                return -3;
            if (RuntimeInformation.RuntimeIdentifier != (Environment.Is64BitProcess ? "win-x64" : "win-x86"))
                return -4;
        }
        if (OperatingSystem.IsBrowser())
        {
            if (RuntimeInformation.ProcessArchitecture != Architecture.Wasm ||
                RuntimeInformation.OSArchitecture != Architecture.Wasm ||
                RuntimeInformation.RuntimeIdentifier != "browser-wasm") return -2;
        }
        return x ^ 11;
    }

    public static int Versions(int x)
    {
        var basic = new Version();
        var partial = new Version(2, 14);
        var build = new Version(2, 14, 3);
        var full = new Version(2, 14, 3, 327679);
        if (basic.ToString() != "0.0" || partial.Build != -1 || partial.Revision != -1) return -1;
        if (full.Major != 2 || full.Minor != 14 || full.Revision != 327679) return -2;
        if (full.MajorRevision != 4 || full.MinorRevision != -1) return -3;
        if (full.ToString(3) != "2.14.3" || full.ToString() != "2.14.3.327679") return -4;
        if (!(basic < partial) || !(partial <= build) || !(full > build) || !(full >= partial)) return -5;
        if (partial.CompareTo(null) != 1 || full.CompareTo(build) != 1 || full.Equals(build)) return -6;
        if (full == null || full != new Version(2, 14, 3, 327679)) return -7;
        return x ^ 19;
    }

    public static int OperatingSystems(int x)
    {
        var os = new OperatingSystem(PlatformID.Unix, new Version(3, 1));
        if (os.VersionString != "Unix 3.1" || os.ServicePack != "" || os.Platform != PlatformID.Unix) return -1;
        if (os.ToString() != os.VersionString || os.Version.Major != 3) return -2;
        if (OperatingSystem.IsWindows())
        {
            var current = Environment.OSVersion;
            var v = current.Version;
            if (current.Platform != PlatformID.Win32NT || current != Environment.OSVersion) return -3;
            if (!OperatingSystem.IsWindowsVersionAtLeast(v.Major, v.Minor, v.Build, v.Revision)) return -4;
            if (OperatingSystem.IsOSPlatformVersionAtLeast("WINDOWS", v.Major + 1)) return -5;
        }
        return x ^ 17;
    }

    public static int Invalid(int x)
    {
        try { _ = new Version(1, 2, -1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "build") x ^= 1; }
        try { _ = new Version(1, 2).ToString(3); }
        catch (ArgumentException e) { if (e.ParamName == "fieldCount") x ^= 2; }
        try { _ = new OperatingSystem((PlatformID)8, new Version(1, 0)); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "platform") x ^= 4; }
        try { _ = new OperatingSystem(PlatformID.Unix, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "version") x ^= 8; }
        try { OperatingSystem.IsOSPlatform(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "platform") x ^= 16; }
        return x;
    }

    public static int ParseVersion(int x)
    {
        if (new Version(" +2 . 14 . 003 ") != new Version(2, 14, 3)) return -1;
        if (Version.Parse("0.1.2147483647.0").ToString(2) != "0.1") return -2;
        try { _ = Version.Parse((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "input") x ^= 1; }
        try { _ = new Version("1.2.3.4.5"); }
        catch (ArgumentException e) { if (e.ParamName == "input") x ^= 2; }
        try { _ = Version.Parse("1.-2"); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "input") x ^= 4; }
        try { _ = Version.Parse("1.2.-3"); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "build") x ^= 8; }
        try { _ = new Version("1..2"); }
        catch (FormatException) { x ^= 16; }
        try { _ = Version.Parse("0.2147483648"); }
        catch (OverflowException) { x ^= 32; }
        return x;
    }
}
