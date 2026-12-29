using System;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;

public static class AttributeCases
{
    public static int ThreadStaticIdentity(int x)
    {
        var first = new ThreadStaticAttribute();
        var second = x < 0 ? first : new ThreadStaticAttribute();
        return ReferenceEquals(first, second) ? 1 : 0;
    }

    public static int ContextStaticIdentity(int x)
    {
        var first = new ContextStaticAttribute();
        var second = x == 0 ? first : new ContextStaticAttribute();
        return ReferenceEquals(first, second) ? 1 : 0;
    }

    public static int ModuleInitializerIdentity(int x)
    {
        var first = new ModuleInitializerAttribute();
        var second = x > 0 ? first : new ModuleInitializerAttribute();
        return ReferenceEquals(first, second) ? 1 : 0;
    }

    public static int PreserveOverridesIdentity(int x)
    {
        var first = new PreserveBaseOverridesAttribute();
        var second = (x & 1) == 0 ? first : new PreserveBaseOverridesAttribute();
        return ReferenceEquals(first, second) ? 1 : 0;
    }

    public static int LoaderByte(int x) =>
        (int)new LoaderOptimizationAttribute(unchecked((byte)x)).Value;

    public static int LoaderEnum(int x)
    {
        var first = new LoaderOptimizationAttribute((LoaderOptimization)x);
        var second = new LoaderOptimizationAttribute((LoaderOptimization)~x);
        return ((int)first.Value << 8) | (int)second.Value;
    }

    public static int DefaultHint(int x) =>
        (int)new DefaultDependencyAttribute((LoadHint)x).LoadHint;

    public static int DependencyProperties(int x)
    {
        var dependency = new DependencyAttribute(x < 0 ? "Nova" : "Nova.Core", (LoadHint)x);
        return dependency.DependentAssembly.Length ^ (int)dependency.LoadHint;
    }

    public static int ReferenceDescription(int x)
    {
        var attr = x == 0 ? new ReferenceAssemblyAttribute() :
            new ReferenceAssemblyAttribute(x < 0 ? "A\0B" : "Reference");
        var text = attr.Description;
        return text is null ? -1 : text.Length;
    }

    public static int ForwardedAssembly(int x)
    {
        var attr = new TypeForwardedFromAttribute(x < 0 ? "A" : "Assembly, Version=1.0.0.0");
        return attr.AssemblyFullName.Length;
    }

    public static int ForwardedAssemblyInvalid(int x)
    {
        try
        {
            return new TypeForwardedFromAttribute(x < 0 ? null! : "").AssemblyFullName.Length;
        }
        catch (ArgumentNullException) { return 1; }
        catch (ArgumentException) { return 2; }
    }

    public static int ForwardedType(int x)
    {
        var attr = new TypeForwardedToAttribute(TypedReference.GetTargetType(__makeref(x)));
        return (object)attr.Destination == (object)TypedReference.GetTargetType(__makeref(x)) ? 1 : 0;
    }

    public static int ForwardedTypeNull(int x) =>
        new TypeForwardedToAttribute(null!).Destination is null ? x : ~x;

    public static int InlineLength(int x) => new InlineArrayAttribute(x).Length;

    public static int FlagsIdentity(int x)
    {
        var first = new FlagsAttribute();
        return ReferenceEquals(first, x == 0 ? first : new FlagsAttribute()) ? 1 : 0;
    }

#pragma warning disable SYSLIB0032 // Construct the legacy marker without relying on its exception policy.
    public static int CorruptedStateIdentity(int x)
    {
        var first = new HandleProcessCorruptedStateExceptionsAttribute();
        return ReferenceEquals(first, x < 0 ? first : new HandleProcessCorruptedStateExceptionsAttribute()) ? 1 : 0;
    }
#pragma warning restore SYSLIB0032

    public static int HandlerIdentity(int x)
    {
        var first = new InterpolatedStringHandlerAttribute();
        return ReferenceEquals(first, x > 0 ? first : new InterpolatedStringHandlerAttribute()) ? 1 : 0;
    }

    public static int EventNames(int x)
    {
        var init = new InitializationEventAttribute(x < 0 ? "Start" : "OnInit");
        var fallback = new DefaultEventAttribute(x == 0 ? null : "Default");
        var name = fallback.Name;
        return init.EventName.Length * 10 + (name is null ? -1 : name.Length);
    }

    public static int DynamicIdentity(int x)
    {
        var first = new DynamicAttribute();
        return ReferenceEquals(first, x == 0 ? first : new DynamicAttribute()) ? 1 : 0;
    }

    public static int HandlerArgumentIdentity(int x)
    {
        var first = new InterpolatedStringHandlerArgumentAttribute(x < 0 ? "arg" : (string)null!);
        var second = x == 0 ? first : new InterpolatedStringHandlerArgumentAttribute("arg");
        return ReferenceEquals(first, second) ? 1 : 0;
    }
}
