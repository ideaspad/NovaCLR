using System;
using System.Globalization;
using System.Resources;

namespace CultureProbe;

// The caller supplies real satellite assemblies to the Microsoft reference process only.
public static class Labels
{
    private static readonly ResourceManager Manager = new ResourceManager("Labels", typeof(Labels).Assembly);

    public static string Select(string key) => Manager.GetString(key);

    public static string Select(string key, CultureInfo culture) => Manager.GetString(key, culture);

    public static ArgumentOutOfRangeException Error() =>
        new ArgumentOutOfRangeException("count", 12.5, Select("origin"));

    public static void Drop() => Manager.ReleaseAllResources();
}
