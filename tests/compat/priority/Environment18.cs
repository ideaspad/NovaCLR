#nullable disable
using System;

public static class VersionSpanCases
{
    public static int Strings(int x)
    {
        if (!Version.TryParse(" +12 . 34 . 5 . 6 ", out var value) || value != new Version(12, 34, 5, 6)) return -1;
        if (Version.TryParse((string)null, out value) || value != null) return -2;
        if (Version.TryParse("1.2.3.4.5", out value) || value != null) return -3;
        if (Version.TryParse("3.2147483648", out value) || value != null) return -4;
        if (Version.TryParse("1.2.-1", out value) || value != null) return -5;
        return Version.TryParse("1.-0", out value) ? x ^ value.Major : -6;
    }

    public static int Characters(int x)
    {
        ReadOnlySpan<char> input = "x123.4567.89.10z".AsSpan(1, 14);
        var parsed = Version.Parse(input);
        if (!Version.TryParse(input, out var value) || parsed != value) return -1;
        if (Version.TryParse("1..2".AsSpan(), out value) || value != null) return -2;
        var buffer = new char[16];
        Span<char> slice = buffer.AsSpan(1, 14);
        if (!parsed.TryFormat(slice, out int count) || count != 14 || buffer[0] != 0 || buffer[15] != 0) return -3;
        if (Version.Parse(slice) != parsed) return -4;
        if (!parsed.TryFormat(slice, 2, out count) || count != 8) return -5;
        return x ^ count;
    }

    public static int Bytes(int x)
    {
        byte[] data = new byte[8];
        data[1] = 49;
        data[2] = 50;
        data[3] = 46;
        data[4] = 51;
        data[5] = 52;
        ReadOnlySpan<byte> input = data;
        input = input.Slice(1, 5);
        var parsed = Version.Parse(input);
        if (!Version.TryParse(input, out var value) || parsed != value || parsed != new Version(12, 34)) return -1;
        data[3] = 255;
        if (Version.TryParse(input, out value) || value != null) return -2;
        Span<byte> dest = data;
        dest = dest.Slice(2, 5);
        if (!parsed.TryFormat(dest, out int count) || count != 5 || data[1] != 49 || data[7] != 0) return -3;
        if (data[2] != 49 || data[3] != 50 || data[4] != 46 || data[5] != 51 || data[6] != 52) return -4;
        if (!parsed.TryFormat(dest, 1, out count) || count != 2) return -5;
        return x ^ count;
    }

    public static int PartialWrites(int x)
    {
        var version = new Version(123, 4567, 89, 10);
        int total = 0;
        for (int capacity = 0; capacity <= 14; ++capacity)
        {
            var chars = new char[16];
            var bytes = new byte[16];
            bool a = version.TryFormat(new Span<char>(chars, 1, capacity), out int c);
            Span<byte> view = bytes;
            bool b = version.TryFormat(view.Slice(1, capacity), out int d);
            if (a != b || c != d || a != (capacity == 14) || c != (a ? 14 : 0)) return -1;
            for (int j = 0; j < 16; j++)
            {
                if (chars[j] != bytes[j]) return -2;
                if (chars[j] != 0) total += j * chars[j];
            }
        }
        return x ^ total;
    }

    public static int InvalidCounts(int x)
    {
        var version = new Version(1, 2);
        var chars = new Span<char>(new char[4]);
        Span<byte> bytes = new byte[4];
        try { version.TryFormat(chars, -1, out int ignored); }
        catch (ArgumentException e) { if (e.ParamName == "fieldCount") x ^= 1; }
        try { version.TryFormat(bytes, 3, out int ignored); }
        catch (ArgumentException e) { if (e.ParamName == "fieldCount") x ^= 2; }
        if (!version.TryFormat(chars, 0, out int written) || written != 0) return -1;
        return x;
    }

    public static int PlatformVersions(int x)
    {
        if (OperatingSystem.IsAndroidVersionAtLeast(0) != OperatingSystem.IsAndroid()) return -1;
        if (OperatingSystem.IsFreeBSDVersionAtLeast(0) != OperatingSystem.IsFreeBSD()) return -2;
        if (OperatingSystem.IsIOSVersionAtLeast(0) != OperatingSystem.IsIOS()) return -3;
        if (OperatingSystem.IsTvOSVersionAtLeast(0) != OperatingSystem.IsTvOS()) return -4;
        if (OperatingSystem.IsWatchOSVersionAtLeast(0) != OperatingSystem.IsWatchOS()) return -5;
        if (OperatingSystem.IsMacCatalystVersionAtLeast(0) != OperatingSystem.IsMacCatalyst()) return -6;
        if (OperatingSystem.IsMacOSVersionAtLeast(0) != OperatingSystem.IsMacOS()) return -7;
        if (OperatingSystem.IsOSPlatform("WASI") != OperatingSystem.IsWasi()) return -8;
        return x ^ 23;
    }
}
