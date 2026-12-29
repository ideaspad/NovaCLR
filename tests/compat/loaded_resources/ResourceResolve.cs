using System.Reflection;
using System.Resources;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;
using System.Runtime.Loader;

public static partial class ResourceLifetime
{
    private static int trace;
    private static int baseline;
    private static int firstChance;

    private static Assembly? Decline(object? sender, ResolveEventArgs args)
    {
        if (sender != AppDomain.CurrentDomain || !ReferenceEquals(AppDomain.CurrentDomain, sender) ||
            ReferenceEquals(AppDomain.CurrentDomain, new object()) ||
            args.RequestingAssembly != Assembly.GetExecutingAssembly()
            || args.Name != "Neutral.bin") trace = -100;
        trace = 10 * trace + 1;
        return null;
    }

    private static Assembly Accept(object? sender, ResolveEventArgs args)
    {
        trace = 10 * trace + 2;
        return Provider();
    }

    private static Assembly Provider()
    {
        var input = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        var result = AssemblyLoadContext.Default.LoadFromStream(input);
        input.Close();
        return result;
    }

    private static Assembly Reject(object? sender, ResolveEventArgs args)
    {
        trace = 10 * trace + 3;
        throw new InvalidOperationException("unexpected third handler");
    }

    public static int ResolveMissing(int value)
    {
        trace = 0;
        var domain = AppDomain.CurrentDomain;
        var entry = Assembly.GetExecutingAssembly();
        var handler = new ResolveEventHandler(Decline);
        domain.ResourceResolve += handler;
        int flags = 0;
        if (entry.GetManifestResourceStream("Catalog.dll")!.ReadByte() == 'M' && trace == 0) flags |= 1;
        if (entry.GetManifestResourceStream("Neutral.bin") == null && trace == 1) flags |= 2;
        domain.ResourceResolve -= handler;
        if (entry.GetManifestResourceStream("Neutral.bin") == null && trace == 1) flags |= 4;
        return value ^ flags;
    }

    public static int ResolveDefault(int value)
    {
        trace = 0;
        var domain = AppDomain.CurrentDomain;
        var entry = Assembly.GetExecutingAssembly();
        var first = new ResolveEventHandler(Decline);
        var second = new ResolveEventHandler(Accept);
        var third = new ResolveEventHandler(Reject);
        domain.ResourceResolve += first;
        domain.ResourceResolve += second;
        domain.ResourceResolve += third;
        int flags = 0;
        var a = entry.GetManifestResourceStream("Neutral.bin");
        var b = entry.GetManifestResourceStream("Neutral.bin");
        if (a != null && b != null && a.ReadByte() == 'O' && b.ReadByte() == 'O') flags |= 1;
        if (trace == 1212) flags |= 2;
        domain.ResourceResolve -= third;
        domain.ResourceResolve -= second;
        domain.ResourceResolve -= first;
        if (entry.GetManifestResourceStream("Neutral.bin") == null && trace == 1212) flags |= 4;
        return value ^ flags;
    }

    private static Assembly ReturnCollectible(object? sender, ResolveEventArgs args)
    {
        ++trace;
        return ReleaseOwner();
    }

    public static int ResolveCollectible(int value)
    {
        trace = 0;
        var domain = AppDomain.CurrentDomain;
        var entry = Assembly.GetExecutingAssembly();
        var handler = new ResolveEventHandler(ReturnCollectible);
        domain.ResourceResolve += handler;
        int flags = 0;
        try { entry.GetManifestResourceStream("Neutral.bin"); }
        catch (NotSupportedException) { flags |= 1; }
        if (trace == 1) flags |= 2;
        domain.ResourceResolve -= handler;
        if (entry.GetManifestResourceStream("Neutral.bin") == null && trace == 1) flags |= 4;
        return value ^ flags;
    }

    private static Assembly? Inspect(object? sender, ResolveEventArgs args)
    {
        // The requesting image is already unloading. The event arguments are
        // its only remaining reference when this callback forces collection.
        if (Collect() == baseline + 1) trace |= 1;
        if (sender == AppDomain.CurrentDomain && args.Name == "neutral.bin" &&
            args.RequestingAssembly!.FullName == Identity &&
            args.RequestingAssembly.GetManifestResourceStream("Neutral.bin")!.ReadByte() == 'O') trace |= 2;
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool MissingOnReleasedOwner() =>
        ReleaseOwner().GetManifestResourceStream("neutral.bin") == null;

    public static int ResolveRequester(int value)
    {
        trace = 0;
        baseline = Collect();
        var domain = AppDomain.CurrentDomain;
        var handler = new ResolveEventHandler(Inspect);
        domain.ResourceResolve += handler;
        bool missing = MissingOnReleasedOwner();
        domain.ResourceResolve -= handler;
        if (missing && Collect() == baseline) trace |= 4;
        return value ^ trace;
    }

    private static Assembly? Self(object? sender, ResolveEventArgs args)
    {
        ++trace;
        return trace == 1 ? args.RequestingAssembly : null;
    }

    public static int ResolveOnce(int value)
    {
        trace = 0;
        var domain = AppDomain.CurrentDomain;
        var entry = Assembly.GetExecutingAssembly();
        var handler = new ResolveEventHandler(Self);
        domain.ResourceResolve += handler;
        int flags = 0;
        if (entry.GetManifestResourceStream("Unknown.bin") == null) flags |= 1;
        if (trace == 1) flags |= 2;
        domain.ResourceResolve -= handler;
        if (entry.GetManifestResourceStream("Unknown.bin") == null && trace == 1) flags |= 4;
        return value ^ flags;
    }

    private static Assembly? Nested(object? sender, ResolveEventArgs args)
    {
        if (args.Name == "Outer.bin")
        {
            trace |= 1;
            try { args.RequestingAssembly!.GetManifestResourceStream("Inner.bin"); }
            finally { trace |= 4; }
        }
        if (args.Name == "Inner.bin")
        {
            trace |= 2;
            throw new InvalidOperationException("inner");
        }
        return null;
    }

    private static void ObserveThrow(object? sender, FirstChanceExceptionEventArgs args)
    {
        if (args.Exception is InvalidOperationException) firstChance = firstChance * 10 + trace;
    }

    public static int ResolveNested(int value)
    {
        trace = 0;
        firstChance = 0;
        var domain = AppDomain.CurrentDomain;
        var entry = Assembly.GetExecutingAssembly();
        var handler = new ResolveEventHandler(Nested);
        var observer = new EventHandler<FirstChanceExceptionEventArgs>(ObserveThrow);
        domain.ResourceResolve += handler;
        domain.FirstChanceException += observer;
        int flags = 0;
        try { entry.GetManifestResourceStream("Outer.bin"); }
        // Resource resolution crosses a runtime callback boundary. The
        // nested handler's finally has run before the caller evaluates this filter.
        catch (InvalidOperationException error) when (error.Message == "inner" && trace == 7)
        {
            if (trace == 7 && error.TargetSite!.Name == nameof(Nested) &&
                error.StackTrace!.Contains("Nested(Object sender, ResolveEventArgs args)") &&
                error.StackTrace.Contains("ResolveNested(Int32 value)")) flags |= 1;
        }
        domain.FirstChanceException -= observer;
        if (trace == 7 && firstChance == 337) flags |= 2;
        domain.ResourceResolve -= handler;
        if (entry.GetManifestResourceStream("Outer.bin") == null && trace == 7) flags |= 4;
        return value ^ flags;
    }

    private sealed class Recipient
    {
        public int Marker;

        public Assembly Supply(object? sender, ResolveEventArgs args)
        {
            if (Marker == 83) trace |= 2;
            return Assembly.GetExecutingAssembly();
        }
    }

    private static Recipient? recipient;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Install()
    {
        recipient = new Recipient { Marker = 83 };
        var domain = AppDomain.CurrentDomain;
        domain.ResourceResolve += new ResolveEventHandler(RemoveAndCollect);
        domain.ResourceResolve += new ResolveEventHandler(recipient.Supply);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Remove()
    {
        var domain = AppDomain.CurrentDomain;
        domain.ResourceResolve -= new ResolveEventHandler(RemoveAndCollect);
        domain.ResourceResolve -= new ResolveEventHandler(recipient!.Supply);
        recipient = null;
    }

    private static Assembly? RemoveAndCollect(object? sender, ResolveEventArgs args)
    {
        Remove();
        Collect();
        trace |= 1;
        return null;
    }

    public static int ResolveSnapshot(int value)
    {
        trace = 0;
        Install();
        var entry = Assembly.GetExecutingAssembly();
        if (entry.GetManifestResourceStream("Lost.bin") == null &&
            entry.GetManifestResourceStream("Lost.bin") == null && trace == 3) trace |= 4;
        return value ^ trace;
    }

    private static Assembly? RedirectLabels(object? sender, ResolveEventArgs args)
    {
        if (args.Name != "Labels.resources" || args.RequestingAssembly != Assembly.GetExecutingAssembly())
            return null;
        var provider = Accept(sender, args);
        // Allocate more resource records and collect during the outer lookup.
        var nested = new ResourceManager("Labels", provider);
        Collect();
        if (nested.GetString("Title")!.Length != 15) return null;
        return provider;
    }

    public static int ResolveManager(int value)
    {
        trace = 0;
        var domain = AppDomain.CurrentDomain;
        var handler = new ResolveEventHandler(RedirectLabels);
        var labels = new ResourceManager("Labels", Assembly.GetExecutingAssembly());
        domain.ResourceResolve += handler;
        int flags = 0;
        if (labels.GetString("Title")!.Length == 15 && labels.GetString("Title")!.Length == 15 &&
            trace == 2) flags |= 1;
        labels.ReleaseAllResources();
        if (labels.GetString("Title")!.Length == 15 && trace == 22) flags |= 2;
        domain.ResourceResolve -= handler;
        labels.ReleaseAllResources();
        try { labels.GetString("Title"); }
        catch (MissingManifestResourceException) { if (trace == 22) flags |= 4; }
        return value ^ flags;
    }

    private static Assembly? SecondProbe(object? sender, ResolveEventArgs args)
    {
        if (args.Name != "Labels.resources") return null;
        ++trace;
        return trace == 2 || trace == 4 ? Provider() : null;
    }

    public static int ResolveSet(int value)
    {
        trace = 0;
        var culture = System.Globalization.CultureInfo.InvariantCulture;
        var domain = AppDomain.CurrentDomain;
        var handler = new ResolveEventHandler(SecondProbe);
        var labels = new ResourceManager("Labels", Assembly.GetExecutingAssembly());
        domain.ResourceResolve += handler;
        int flags = 0;
        if (labels.GetResourceSet(culture, false, true) == null && trace == 2) flags |= 1;
        var found = labels.GetResourceSet(culture, true, false);
        if (found != null && found.GetString("Title")!.Length == 15 &&
            found == labels.GetResourceSet(culture, false, false) && trace == 4) flags |= 2;
        labels.ReleaseAllResources();
        try { labels.GetResourceSet(culture, true, true); }
        catch (MissingManifestResourceException) { if (trace == 6) flags |= 4; }
        domain.ResourceResolve -= handler;
        return value ^ flags;
    }
}
