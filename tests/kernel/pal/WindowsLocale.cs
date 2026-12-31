// Independent .NET 10.0.14 reference and raw Windows globalization inputs.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;

static unsafe class WindowsLocale
{
    [DllImport("kernel32.dll", ExactSpelling = true)]
    static extern int GetUserPreferredUILanguages(uint flags, uint* count, char* output, uint* size);

    [DllImport("kernel32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    static extern int GetLocaleInfoEx(string locale, uint field, char* output, int size);

    static string Locale(string locale, uint field)
    {
        char* buffer = stackalloc char[530];
        int n = GetLocaleInfoEx(locale, field, buffer, 530);
        return n > 0 ? new string(buffer, 0, n - 1) : "<absent>";
    }

    static void TraceFallback(CultureInfo start, CultureInfo neutral, bool parents)
    {
        Type manager = typeof(object).Assembly.GetType("System.Resources.ResourceFallbackManager", true);
        var path = (IEnumerable<CultureInfo>)Activator.CreateInstance(manager,
            BindingFlags.Instance | BindingFlags.NonPublic, null, new object[] { start, neutral, parents }, null);
        Console.Write($"fallback {start.Name} neutral={neutral?.Name ?? "-"} parents={parents}");
        foreach (CultureInfo item in path)
            Console.Write(" [" + item.Name + "]");
        Console.WriteLine();
    }

    public static int Main()
    {
        if (Environment.Version != new Version(10, 0, 14)) return 2;
        uint count = 0, size = 0;
        if (GetUserPreferredUILanguages(8, &count, null, &size) == 0) return 3;
        Console.WriteLine($"query {count} {size}");
        char[] names = new char[size];
        fixed (char* p = names)
            if (GetUserPreferredUILanguages(8, &count, p, &size) == 0) return 4;
        Console.WriteLine($"read {count} {size} " + new string(names, 0, (int)size).Replace('\0', '|'));
        Console.WriteLine("user " + Locale(null, 0x5c));
        Console.WriteLine("system " + Locale("!x-sys-default-locale", 0x5c));
        var ui = CultureInfo.CurrentUICulture;
        var mode = typeof(object).Assembly.GetType("System.Globalization.GlobalizationMode", true);
        foreach (string property in new[] { "Invariant", "UseNls" })
            Console.WriteLine(property + "=" +
                mode.GetProperty(property, BindingFlags.Static | BindingFlags.NonPublic).GetValue(null));
        Console.WriteLine($"CurrentCulture=[{CultureInfo.CurrentCulture.Name}] UI=[{ui.Name}] readOnly={ui.IsReadOnly}");
        TraceFallback(ui, null, true);
        var region = RegionInfo.CurrentRegion;
        Console.WriteLine($"region=[{region.Name}] ISO=[{region.TwoLetterISORegionName}]");
        Console.WriteLine($"CoreCLR={Environment.Version} CoreLib={typeof(object).Module.ModuleVersionId}");
        bool hasSwitch = AppContext.TryGetSwitch("System.Resources.UseSystemResourceKeys", out bool keys);
        Console.WriteLine($"UseSystemResourceKeys configured={hasSwitch} value={keys}");
        if (keys) return 5;
        if (ui.Name.Length != 0)
        {
            foreach (string name in new[] { "zh-CN", "zh-HK", "en-GB", "es-MX", "sr-Latn-RS" })
            {
                var sample = CultureInfo.GetCultureInfo(name);
                Console.WriteLine($"parent {name} NLS=[{Locale(name, 0x6d)}] managed=[{sample.Parent.Name}]");
                TraceFallback(sample, null, true);
                TraceFallback(sample, sample.Parent, true);
                TraceFallback(sample, null, false);
            }
        }
        return 0;
    }
}
