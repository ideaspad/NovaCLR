using System;
using System.Diagnostics.CodeAnalysis;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class Language23Cases
{
    public static int ExtensionRelaxations(int x) =>
        x.RelaxationBits ^ (int)new MethodImplAttribute(MethodImplOptions.NoInlining).Value;

    public static int NullLabels(int x)
    {
        var m = new AssemblyMetadataAttribute(null, x < 0 ? "A" : null);
        try
        {
            var version = new AssemblyFileVersionAttribute(x == 0 ? null : "v1");
            return version.Version.Length + (m.Value == null ? 1 : 2) + (m.Key == null ? 4 : 8);
        }
        catch (ArgumentNullException) { return 101; }
    }

    public static int ImplDefault(int x)
    {
        var a = new MethodImplAttribute();
        return x ^ (int)a.Value ^ ((int)a.MethodCodeType << 3);
    }

    public static int ImplShort(int x) =>
        (int)new MethodImplAttribute(unchecked((short)(x ^ 0x80a5))).Value;

    public static int ImplOptions(int x) =>
        (int)new MethodImplAttribute((MethodImplOptions)x).Value;

    public static int ImplAlias(int x)
    {
        var a = new MethodImplAttribute((MethodImplOptions)~x) { MethodCodeType = (MethodCodeType)x };
        var b = new MethodImplAttribute { MethodCodeType = MethodCodeType.Native };
        var alias = x < 0 ? a : b;
        alias.MethodCodeType = (MethodCodeType)(x ^ 0x456789);
        return ((int)a.MethodCodeType * 31 + (int)b.MethodCodeType) ^ (int)a.Value;
    }

    public static int ImplNull(int x)
    {
        MethodImplAttribute a = x == 0 ? null : new MethodImplAttribute();
        try
        {
            a.MethodCodeType = (MethodCodeType)x;
            return (int)a.MethodCodeType;
        }
        catch (NullReferenceException) { return -181; }
    }

    public static int Relaxations(int x)
    {
        var flags = new CompilationRelaxationsAttribute((CompilationRelaxations)x);
        var bits = new CompilationRelaxationsAttribute(x ^ 0x55555555);
        return flags.CompilationRelaxations + 13 * bits.CompilationRelaxations;
    }

    public static int FixedElements(int x)
    {
        var a = new FixedBufferAttribute(x < 0 ? typeof(int) : typeof(string), x);
        return a.Length ^ (a.ElementType == typeof(int) ? 7 : 9);
    }

    public static int AnalysisConditions(int x)
    {
        var a = new NotNullWhenAttribute(x == 0);
        var b = new MaybeNullWhenAttribute(x < 0);
        var c = new DoesNotReturnIfAttribute(x > 0);
        return (a.ReturnValue ? 1 : 0) + (b.ReturnValue ? 2 : 0) + (c.ParameterValue ? 4 : 0);
    }

    public static int AnalysisMarkers(int x)
    {
        if (new AllowNullAttribute() == null || new DisallowNullAttribute() == null) return -1;
        if (new MaybeNullAttribute() == null || new NotNullAttribute() == null) return -2;
        if (new DoesNotReturnAttribute() == null || new SetsRequiredMembersAttribute() == null) return -3;
        if (new UnscopedRefAttribute() == null || new SkipLocalsInitAttribute() == null) return -4;
        return x;
    }

    public static int LayoutMarkers(int x)
    {
        if (new FixedAddressValueTypeAttribute() == null || new UnsafeValueTypeAttribute() == null) return -1;
        if (new DisableRuntimeMarshallingAttribute() == null) return -2;
        return x;
    }

    public static int AnalysisNames(int x)
    {
        var text = x == 0 ? "" : x < 0 ? "arg" : "Name";
        var a = new NotNullIfNotNullAttribute(text);
        var b = new FeatureSwitchDefinitionAttribute(text);
        var c = new UnsafeAccessorTypeAttribute(text);
        return a.ParameterName.Length + b.SwitchName.Length * 7 + c.TypeName.Length * 13;
    }

    public static int AssemblyLabels(int x)
    {
        string s = x < 0 ? "x\0y" : "Name";
        return new AssemblyCompanyAttribute(s).Company.Length +
               new AssemblyConfigurationAttribute(s).Configuration.Length +
               new AssemblyCopyrightAttribute(s).Copyright.Length +
               new AssemblyCultureAttribute(s).Culture.Length +
               new AssemblyDefaultAliasAttribute(s).DefaultAlias.Length +
               new AssemblyDescriptionAttribute(s).Description.Length +
               new AssemblyFileVersionAttribute(s).Version.Length;
    }

    public static int AssemblyValues(int x)
    {
        string s = x == 0 ? "" : "1.2";
        var labels = new AssemblyMetadataAttribute(s, "abcd");
        return labels.Key.Length + labels.Value.Length * 5 +
               new AssemblyInformationalVersionAttribute(s).InformationalVersion.Length +
               new AssemblyProductAttribute(s).Product.Length +
               new AssemblyTitleAttribute(s).Title.Length +
               new AssemblyTrademarkAttribute(s).Trademark.Length +
               new AssemblyVersionAttribute(s).Version.Length +
               (new AssemblyDelaySignAttribute(x > 0).DelaySign ? 31 : -17);
    }
}

internal static class Language23Extensions
{
    extension(int bits)
    {
        public int RelaxationBits => new CompilationRelaxationsAttribute(bits | 8).CompilationRelaxations;
    }
}
