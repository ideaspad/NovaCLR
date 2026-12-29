using System;
using System.Runtime.CompilerServices;

// Exercise even obsolete metadata markers directly; this does not enable their old runtime policies.
#pragma warning disable CS0618, SYSLIB0009, SYSLIB0015, SYSLIB0025
public static class LanguageAttributeCases
{
    public static int MarkerIdentity(int x)
    {
        int result = x;
        var m0 = new CallerFilePathAttribute();
        if (ReferenceEquals(m0, (x & 1) != 0 ? m0 : new CallerFilePathAttribute())) result ^= 1;
        var m1 = new CallerLineNumberAttribute();
        if (ReferenceEquals(m1, (x & 2) != 0 ? m1 : new CallerLineNumberAttribute())) result ^= 2;
        var m2 = new CallerMemberNameAttribute();
        if (ReferenceEquals(m2, (x & 4) != 0 ? m2 : new CallerMemberNameAttribute())) result ^= 4;
        var m3 = new CompilerGeneratedAttribute();
        if (ReferenceEquals(m3, (x & 8) != 0 ? m3 : new CompilerGeneratedAttribute())) result ^= 8;
        var m4 = new CompilerGlobalScopeAttribute();
        if (ReferenceEquals(m4, (x & 16) != 0 ? m4 : new CompilerGlobalScopeAttribute())) result ^= 16;
        var m5 = new CompilerLoweringPreserveAttribute();
        if (ReferenceEquals(m5, (x & 32) != 0 ? m5 : new CompilerLoweringPreserveAttribute())) result ^= 32;
        var m6 = new DisablePrivateReflectionAttribute();
        if (ReferenceEquals(m6, (x & 64) != 0 ? m6 : new DisablePrivateReflectionAttribute())) result ^= 64;
        var m7 = new DiscardableAttribute();
        if (ReferenceEquals(m7, (x & 128) != 0 ? m7 : new DiscardableAttribute())) result ^= 128;
        var m8 = new ExtensionAttribute();
        if (ReferenceEquals(m8, (x & 256) != 0 ? m8 : new ExtensionAttribute())) result ^= 256;
        var m9 = new IsByRefLikeAttribute();
        if (ReferenceEquals(m9, (x & 512) != 0 ? m9 : new IsByRefLikeAttribute())) result ^= 512;
        var m10 = new IsReadOnlyAttribute();
        if (ReferenceEquals(m10, (x & 1024) != 0 ? m10 : new IsReadOnlyAttribute())) result ^= 1024;
        var m11 = new IsUnmanagedAttribute();
        if (ReferenceEquals(m11, (x & 2048) != 0 ? m11 : new IsUnmanagedAttribute())) result ^= 2048;
        var m12 = new ParamCollectionAttribute();
        if (ReferenceEquals(m12, (x & 4096) != 0 ? m12 : new ParamCollectionAttribute())) result ^= 4096;
        var m13 = new RequiredMemberAttribute();
        if (ReferenceEquals(m13, (x & 8192) != 0 ? m13 : new RequiredMemberAttribute())) result ^= 8192;
        var m14 = new RequiresLocationAttribute();
        if (ReferenceEquals(m14, (x & 16384) != 0 ? m14 : new RequiresLocationAttribute())) result ^= 16384;
        var m15 = new ScopedRefAttribute();
        if (ReferenceEquals(m15, (x & 32768) != 0 ? m15 : new ScopedRefAttribute())) result ^= 32768;
        var m16 = new SkipLocalsInitAttribute();
        if (ReferenceEquals(m16, (x & 65536) != 0 ? m16 : new SkipLocalsInitAttribute())) result ^= 65536;
        var m17 = new SpecialNameAttribute();
        if (ReferenceEquals(m17, (x & 131072) != 0 ? m17 : new SpecialNameAttribute())) result ^= 131072;
        var m18 = new StringFreezingAttribute();
        if (ReferenceEquals(m18, (x & 262144) != 0 ? m18 : new StringFreezingAttribute())) result ^= 262144;
        var m19 = new SuppressIldasmAttribute();
        if (ReferenceEquals(m19, (x & 524288) != 0 ? m19 : new SuppressIldasmAttribute())) result ^= 524288;
        return result;
    }

    public static int HandlerArguments(int x)
    {
        var names = new string[2];
        names[0] = "a";
        names[1] = "b";
        var attribute = new InterpolatedStringHandlerArgumentAttribute(names);
        attribute.Arguments[1] = x < 0 ? "target" : "format";
        names[0] = x == 0 ? "name" : "x";
        return names[1].Length * 31 + attribute.Arguments[0].Length;
    }

    public static int SingleArgument(int x)
    {
        var item = new InterpolatedStringHandlerArgumentAttribute(x < 0 ? null! : "item");
        var words = item.Arguments;
        int size = words[0] is null ? -1 : words[0].Length;
        words[0] = "changed";
        return size * 10 + item.Arguments[0].Length;
    }

    public static int NameMetadata(int x)
    {
        var name = x < 0 ? "x" : "name";
        var property = new AccessedThroughPropertyAttribute(name);
        var caller = new CallerArgumentExpressionAttribute(name);
        var marker = new ExtensionMarkerAttribute(name);
        var index = new IndexerNameAttribute(name);
        return property.PropertyName.Length + caller.ParameterName.Length * 3 + marker.Name.Length * 5 +
            (ReferenceEquals(index, new IndexerNameAttribute(name)) ? 1 : 0);
    }

    public static int Feature(int x)
    {
        var a = new CompilerFeatureRequiredAttribute(x < 0 ? "feature" : "custom") { IsOptional = x == 0 };
        var b = new CompilerFeatureRequiredAttribute("b");
        return a.FeatureName.Length + (a.IsOptional ? 17 : 0) + (b.IsOptional ? 37 : 0);
    }

    public static int Friend(int x)
    {
        var a = new InternalsVisibleToAttribute(x == 0 ? "A" : "Tools");
        int before = a.AllInternalsVisible ? 31 : 0;
        a.AllInternalsVisible = x > 0;
        return before + a.AssemblyName.Length + (a.AllInternalsVisible ? 7 : 0);
    }

    public static int Wrap(int x)
    {
        var a = new RuntimeCompatibilityAttribute();
        int before = a.WrapNonExceptionThrows ? 23 : 0;
        a.WrapNonExceptionThrows = x < 0;
        return before + (a.WrapNonExceptionThrows ? 1 : 0);
    }

    public static int CompileRules(int x) =>
        new OverloadResolutionPriorityAttribute(x).Priority ^
        new RefSafetyRulesAttribute(unchecked(x + 51)).Version;

    public static int NullableFlags(int x)
    {
        var flags = new byte[2];
        flags[0] = (byte)x;
        var first = new NullableAttribute(flags);
        var second = new NullableAttribute((byte)(x + 1));
        first.NullableFlags[1] = (byte)(~x);
        int visibility = new NullablePublicOnlyAttribute(x < 0).IncludesInternals ? 1 : 0;
        return flags[1] + second.NullableFlags[0] * 3 + new NullableContextAttribute((byte)x).Flag * 5 + visibility;
    }

    public static int TypeMetadata(int x)
    {
        var builder = new CollectionBuilderAttribute(TypedReference.GetTargetType(__makeref(x)), "Make");
        var state = new StateMachineAttribute(TypedReference.GetTargetType(__makeref(x)));
        var iterator = new IteratorStateMachineAttribute(TypedReference.GetTargetType(__makeref(x)));
        return builder.MethodName.Length +
            ((object)builder.BuilderType == (object)state.StateMachineType ? 31 : 0) +
            (iterator is null ? 0 : 7);
    }

    public static int TupleNames(int x)
    {
        try
        {
            var names = new TupleElementNamesAttribute(x < 0 ? null! : new string[2]);
            return names is null ? 0 : 1;
        }
        catch (ArgumentNullException) { return -1; }
    }
}
#pragma warning restore CS0618, SYSLIB0009, SYSLIB0015, SYSLIB0025
