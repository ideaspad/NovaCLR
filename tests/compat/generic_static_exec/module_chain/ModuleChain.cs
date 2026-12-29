using System;
using System.Runtime.CompilerServices;
using A = First.State;
using B = Second.State;
using C = Third.State;

public static class Chain
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ProbeA() => A.Stage * 1000000 + A.Snapshot * 1000 + A.Runs * 100 + A.Calls;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ProbeC() => C.Stage * 1000000 + C.Snapshot * 1000 + C.Runs * 100 + C.Calls;

    private static int Cause(TypeInitializationException fault)
    {
        if (fault.TypeName != "<Module>") return -10;
        if (fault.InnerException is DivideByZeroException) return -1;
        if (fault.InnerException is TypeInitializationException inner &&
            inner.TypeName == "<Module>" && inner.InnerException is DivideByZeroException) return -2;
        return -20;
    }

    public static int ReadA(int n)
    {
        try { return n ^ ProbeA(); }
        catch (TypeInitializationException fault) { return n ^ Cause(fault); }
    }

    public static int ReadB(int n) =>
        n ^ (B.Stage * 1000000 + B.Snapshot * 1000 + B.Runs * 100 + B.Calls);

    public static int ReadC(int n)
    {
        try { return n ^ ProbeC(); }
        catch (TypeInitializationException fault) { return n ^ Cause(fault); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TypeInitializationException Failure(bool first)
    {
        try { if (first) ProbeA(); else ProbeC(); }
        catch (TypeInitializationException fault) { return fault; }
        return null;
    }

    public static int Identity(int n)
    {
        var a = Failure(true);
        var c = Failure(false);
        int mask = ReferenceEquals(a, Failure(true)) ? 1 : 0;
        if (ReferenceEquals(c, Failure(false))) mask |= 2;
        if (a == null || c == null) mask |= 4;
        else if (!ReferenceEquals(a, c) &&
                 (ReferenceEquals(a.InnerException, c) || ReferenceEquals(c.InnerException, a))) mask |= 8;
        return n ^ mask;
    }

    private static void Row(Func<int, int> call)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine($"Chain\t{call.Method.Name}\t{string.Join('\t', Array.ConvertAll(inputs, call.Invoke))}");
    }

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        if (args[0] == "A") Row(ReadA);
        else if (args[0] == "C") Row(ReadC);
        else Row(ReadB);
        Row(ReadA);
        Row(ReadC);
        Row(ReadB);
        Row(Identity);
        Row(ReadC);
        Row(ReadA);
        Row(ReadB);
    }
}
