using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static partial class TypedFrames
{
    private static Assembly[] ImageSnapshot() => AppDomain.CurrentDomain.GetAssemblies();
    private static AssemblyName[] NameSnapshot() => Assembly.GetExecutingAssembly().GetReferencedAssemblies();
    private static IEnumerable<Assembly> ImageQuery() => AssemblyLoadContext.Default.Assemblies;
    private static IEnumerable<AssemblyLoadContext> ContextQuery() => AssemblyLoadContext.All;

    private static int ReadImages(Assembly[] images)
    {
        GC.Collect();
        Assembly current = Assembly.GetExecutingAssembly();
        int count = 0;
        for (int i = 0; i < images.Length; ++i)
        {
            if (images[i] == current) ++count;
        }
        try
        {
            return images[images.Length] == current ? -11 : -12;
        }
        catch (IndexOutOfRangeException)
        {
            return count;
        }
    }

    private static int ReadNames(AssemblyName[] names)
    {
        GC.Collect();
        int count = 0;
        for (int i = 0; i < names.Length; ++i)
        {
            if (names[i].Name == "System.Runtime") ++count;
        }
        int previous = -1;
        try
        {
            return names[previous].Name == "System.Runtime" ? -21 : -22;
        }
        catch (IndexOutOfRangeException)
        {
            return count << 1;
        }
    }

    private static int HasImage(IEnumerable<Assembly> images)
    {
        GC.Collect();
        return images.Contains(Assembly.GetExecutingAssembly()) ? 4 : 0;
    }

    private static int HasContext(IEnumerable<AssemblyLoadContext> contexts)
    {
        GC.Collect();
        return contexts.Contains(AssemblyLoadContext.Default) ? 8 : 0;
    }

    // The produced container goes straight into the consumer. No caller local
    // or other stack copy can retain it when the consumer requests collection.
    public static int Sequences(int input) =>
        input ^ ReadImages(ImageSnapshot()) ^ ReadNames(NameSnapshot())
              ^ HasImage(ImageQuery()) ^ HasContext(ContextQuery());

    private static AssemblyLoadContext[] ContextSnapshot() => AssemblyLoadContext.All.ToArray();

    private static int EnumerateImages(IEnumerable<Assembly> images)
    {
        GC.Collect();
        Assembly current = Assembly.GetExecutingAssembly();
        if (!images.Any() || !images.Contains(current)) return -1;
        Assembly[] copy = images.ToArray();
        GC.Collect();
        if (copy.Length != images.Count()) return -2;
        int count = 0;
        for (int i = 0; i < copy.Length; ++i)
        {
            if (copy[i] == current) ++count;
        }
        return count;
    }

    private static int EnumerateContexts(IEnumerable<AssemblyLoadContext> contexts)
    {
        GC.Collect();
        AssemblyLoadContext current = AssemblyLoadContext.Default;
        if (!contexts.Any() || !contexts.Contains(current)) return -3;
        AssemblyLoadContext[] copy = contexts.ToArray();
        GC.Collect();
        if (copy.Length != contexts.Count()) return -4;
        int count = 0;
        for (int i = 0; i < copy.Length; ++i)
        {
            if (copy[i] == current) ++count;
        }
        return count;
    }

    private static int MergeImages(int input)
    {
        IEnumerable<Assembly> view;
        if ((input & 1) == 0) view = ImageSnapshot();
        else view = ImageQuery();
        GC.Collect();
        return view.Any() ? EnumerateImages(view) : -5;
    }

    private static int MergeContexts(int input)
    {
        IEnumerable<AssemblyLoadContext> view;
        if ((input & 1) == 0) view = ContextQuery();
        else view = ContextSnapshot();
        GC.Collect();
        return view.Any() ? EnumerateContexts(view) : -6;
    }

    public static int Adapt(int input) =>
        input ^ EnumerateImages(ImageSnapshot()) ^ (EnumerateContexts(ContextSnapshot()) << 1)
              ^ (MergeImages(input) << 2) ^ (MergeContexts(input) << 3);

    private static int CompareContextViews(IEnumerable<AssemblyLoadContext> snapshot,
                                           IEnumerable<AssemblyLoadContext> live)
    {
        var temporary = new AssemblyLoadContext("typed-sequence", true);
        GC.Collect();
        int flags = snapshot.Any() && live.Any() ? 1 : 0;
        if (!snapshot.Contains(temporary) && live.Contains(temporary)) flags |= 2;
        if (snapshot.Count() + 1 == live.Count()) flags |= 4;
        if (snapshot.ToArray().Length + 1 == live.ToArray().Length) flags |= 8;
        temporary.Unload();
        return flags;
    }

    public static int ContextViews(int input) =>
        input ^ CompareContextViews(ContextSnapshot(), ContextQuery());

    // T is scalar. The element type of the other slot stays fixed.
    private static Assembly[] PassArray<T>(Assembly[] items, T _) => items;

    private static IEnumerable<Assembly> PassView<T>(IEnumerable<Assembly> items, T _) => items;

    private static Module[] OtherArray<T>(Module[] items, T _) => items;

    private static IEnumerable<AssemblyName> OtherView<T>(IEnumerable<AssemblyName> items, T _) => items;

    public static int UnsupportedArray(int input) => OtherArray(null!, input) == null ? input : -1;

    public static int UnsupportedView(int input) => OtherView(null!, input) == null ? input : -1;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static IEnumerable<Assembly> UnloadedView(int input)
    {
        var owner = new AssemblyLoadContext("suspended-view", true);
        owner.LoadFromStream(new MemoryStream(SequencePayload()));
        IEnumerable<Assembly> view = owner.Assemblies;
        if ((input & 1) == 0) view = PassArray(view.ToArray(), input);
        owner.Unload();
        return PassView(view, (nint)input);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CollectView(int input)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        return input & 1;
    }

    private static int InspectView(IEnumerable<Assembly> view, int live)
    {
        bool frozen = live == 0;
        int expected = frozen ? 1 : 0;
        int flags = view.Any() == frozen ? 1 : 0;
        if (view.Count() == expected) flags |= 2;
        var copy = view.ToArray();
        if (copy.Length == expected) flags |= 4;
        if (frozen)
        {
            const string name = "StreamPayload, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
            if (copy.Length == 1 && copy[0].FullName == name && view.Contains(copy[0])) flags |= 8;
        }
        else if (!view.Contains(Assembly.GetExecutingAssembly())) flags |= 8;
        return flags;
    }

    private static int NullSource(IEnumerable<Assembly> view)
    {
        int flags = 0;
        try { _ = view.Any(); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") flags |= 16; }
        try { _ = view.Count(); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") flags |= 32; }
        try { _ = view.ToArray(); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") flags |= 64; }
        try { _ = view.Contains(Assembly.GetExecutingAssembly()); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") flags |= 128; }
        return flags;
    }

    // Only the first operand keeps the view alive while the second argument runs.
    public static int SuspendedViews(int input) =>
        input ^ InspectView(UnloadedView(input), CollectView(input)) ^ NullSource(null!);
}
