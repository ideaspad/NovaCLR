using System;
using System.Diagnostics.CodeAnalysis;
using System.Runtime.Versioning;

public static class Diagnostic29Cases
{
    public static int Dependencies(int value)
    {
        var local = new DynamicDependencyAttribute("Run");
        var address = new DynamicDependencyAttribute("Main", "Widget", "Widgets");
        var flags = new DynamicDependencyAttribute((DynamicallyAccessedMemberTypes)value, "X", "Y");
        address.Condition = value == 0 ? null : "DEBUG";
        return (int)flags.MemberTypes ^ (int)address.MemberTypes ^
            (local.MemberSignature == "Run" && local.TypeName == null && local.Type == null ? 1 : 2) ^
            (address.TypeName == "Widget" && address.AssemblyName == "Widgets" ? 4 : 8) ^
            (flags.MemberSignature == null && flags.Condition == null ? 16 : 32) ^
            (address.Condition == "DEBUG" ? 64 : 128);
    }

    public static int TypedDependencies(int value)
    {
        var named = new DynamicDependencyAttribute("Main", typeof(string));
        var flags = new DynamicDependencyAttribute((DynamicallyAccessedMemberTypes)value, typeof(int));
        return (int)flags.MemberTypes ^ (flags.Type == typeof(int) ? 1 : 2) ^
            (named.Type == typeof(string) && named.MemberSignature == "Main" ? 4 : 8);
    }

    public static int Contracts(int value)
    {
        string[] names = { "One", "Two" };
        var all = new MemberNotNullAttribute(names);
        var some = new MemberNotNullWhenAttribute(value < 0, names);
        var single = new MemberNotNullAttribute("Alpha");
        var yes = new MemberNotNullWhenAttribute(true, "Beta");
        names[0] = value == 0 ? "New" : "Old";
        single.Members[0] = "Alias";
        return (some.ReturnValue ? 1 : 0) + (all.Members[0] == "New" ? 2 : 0)
            + (some.Members[0] == names[0] ? 4 : 0) + (single.Members[0] == "Alias" ? 8 : 0)
            + (yes.ReturnValue && yes.Members[0] == "Beta" ? 16 : 0) + all.Members.Length;
    }

    public static int Platforms(int value)
    {
        string os = value == 0 ? "windows10.0" : "browser";
        var old = new ObsoletedOSPlatformAttribute(os);
        var later = new ObsoletedOSPlatformAttribute("ios", "Upgrade");
        var denied = new UnsupportedOSPlatformAttribute("other", "Reason");
        later.Url = os;
        return (new SupportedOSPlatformAttribute(os).PlatformName == "browser" ? 1 : 0)
            + (new SupportedOSPlatformGuardAttribute(os).PlatformName == os ? 2 : 0)
            + (new UnsupportedOSPlatformAttribute(os).Message == null ? 4 : 0)
            + (new UnsupportedOSPlatformGuardAttribute(os).PlatformName == os ? 8 : 0)
            + (new TargetPlatformAttribute(os).PlatformName == os ? 16 : 0)
            + (old.Message == null && old.Url == null ? 32 : 0)
            + (later.Url == os && later.Message == "Upgrade" ? 64 : 0)
            + (denied.Message == "Reason" && denied.PlatformName == "other" ? 128 : 0);
    }

    public static int Syntax(int value)
    {
        var format = new StringSyntaxAttribute(value == 0 ? null : "Json");
        return format.Syntax == null ? value : format.Syntax.Length;
    }
}

