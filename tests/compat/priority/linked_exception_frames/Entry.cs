using System;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class Entry
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int First(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.StackTrace); }
    }

    private static int Hash(string text)
    {
        if (text == null) return -1;
        int hash = 17;
        for (int i = 0; i < text.Length; i++)
            hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Target(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.TargetSite.DeclaringType.FullName); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Reflected(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.TargetSite.ReflectedType.FullName); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Source(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.Source); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Count(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).FrameCount; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Owner(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(new StackTrace(error).GetFrame(1).GetMethod().DeclaringType.FullName); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Module(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(new StackTrace(error).GetFrame(0).GetMethod().Module.Name); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TargetModule(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.TargetSite.Module.Name); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Same(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(0).GetMethod() == error.TargetSite ? 1 : 0; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Distinct(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(1).GetMethod() == error.TargetSite ? 1 : 0; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raw0(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(0).GetILOffset(); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raw1(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(1).GetILOffset(); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raw2(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(2).GetILOffset(); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Swap(int x)
    {
        try { return Relay.Node.Swap(x); }
        catch (Exception error) { return Hash(error.StackTrace); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Narrow(int x)
    {
        try { return Relay.Node.Narrow(x); }
        catch (Exception error) { return Hash(error.StackTrace); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fresh(int x)
    {
        try { return Relay.Node.Fresh(x); }
        catch (Exception error) { return Hash(error.StackTrace); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FreshTarget(int x)
    {
        try { return Relay.Node.Fresh(x); }
        catch (Exception error) { return Hash(error.TargetSite.DeclaringType.FullName); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TargetAssembly(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.TargetSite.DeclaringType.Assembly.FullName); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TargetQualified(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.TargetSite.DeclaringType.AssemblyQualifiedName); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TargetModuleName(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return Hash(error.TargetSite.DeclaringType.Module.Name); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int SameModule(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return error.TargetSite.Module == error.TargetSite.DeclaringType.Module ? 1 : 0; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int DistinctOwner(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(1).GetMethod().DeclaringType == error.TargetSite.DeclaringType ? 1 : 0; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int OwnerToken(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error) { return error.TargetSite.DeclaringType.MetadataToken; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FreshCount(int x)
    {
        try { return Relay.Node.Fresh(x); }
        catch (Exception error) { return new StackTrace(error).FrameCount; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FreshPoint(int x)
    {
        try { return Relay.Node.Fresh(x); }
        catch (Exception error) { return new StackTrace(error).GetFrame(0).GetILOffset(); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Direct(int x)
    {
        uint left = unchecked((uint)x);
        uint right = 719;
        try { Origin.Node.Swap(ref left, ref right); }
        catch (Exception error) { return Hash(error.StackTrace) ^ (int)left; }
        return -1;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Again(int x)
    {
        try { return Relay.Node.First(x); }
        catch (Exception error)
        {
            if (error.TargetSite.DeclaringType.Name == null) return -1;
            try { Relay.Node.Fresh(x); }
            catch (InvalidOperationException) { }
            throw;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Twice(int x)
    {
        try { return Again(x); }
        catch (Exception error)
        {
            var trace = new StackTrace(error);
            return Hash(error.StackTrace) ^ Hash(error.TargetSite.DeclaringType.FullName)
                ^ trace.FrameCount ^ trace.GetFrame(0).GetILOffset();
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FrameLimit(int x)
    {
        try { return Relay.Node.Nest(28); }
        catch (Exception error)
        {
            int sum = 0;
            for (int i = 0; i < 2048; ++i) sum += new StackTrace(error).FrameCount;
            return sum;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FrameOverflow(int x)
    {
        try { return Relay.Node.Nest(28); }
        catch (Exception error)
        {
            int sum = 0;
            for (int i = 0; i < 2049; ++i) sum += new StackTrace(error).FrameCount;
            return sum;
        }
    }

    public static int Recover(int x) => unchecked(x * 3 + 257);
}

public static class Oracle
{
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException("reference runtime changed");
        foreach (var method in typeof(Entry).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write($"Entry\t{method.Name}");
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write($"\t{call(x)}");
            Console.WriteLine();
        }
        foreach (var call in new Func<int,int>[] { Relay.Node.First, Relay.Node.Swap, Relay.Node.Narrow, Relay.Node.Fresh })
        {
            try { call(0); }
            catch (Exception e)
            {
                Console.Error.WriteLine(e.StackTrace);
                foreach (var frame in new StackTrace(e).GetFrames())
                    Console.Error.WriteLine($"{frame.GetMethod().Module.Name} {frame.GetMethod().MetadataToken:X8} {frame.GetILOffset()}");
            }
        }
    }
}
