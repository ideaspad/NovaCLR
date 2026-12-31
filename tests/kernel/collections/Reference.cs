using System;
using CollectionCases;

public static class Reference
{
    private static void Verify(string method, int input, int actual, int expected)
    {
        if (actual != expected) throw new InvalidOperationException(method);
        Console.WriteLine($"{method},{input},{actual}");
    }

    public static void Main()
    {
        Console.WriteLine("Method,Input,Result");
#if KERNEL_CASES
        Verify("Dispatch", 7, Nova.Tests.KernelCases.Dispatch(7), 8);
        Verify("Dispatch", -3, Nova.Tests.KernelCases.Dispatch(-3), -2);
#endif
        Verify("Empty", 7, Workload.Empty(7), 7);
        Verify("One", 7, Workload.One(7), 8);
        Verify("One", -3, Workload.One(-3), -2);
        Verify("ListFault", int.MaxValue, Workload.ListFault(int.MaxValue), 41);
        Verify("Alternate", 7, Workload.Alternate(7), 20809);
        Verify("CursorFault", int.MaxValue, Workload.CursorFault(int.MaxValue), 41);
        if (Workload.MixedWrite(1) != 1 || Workload.MixedWrite(-1) != 43 || Workload.Repeated(7) != 18)
            throw new InvalidOperationException("version or repeated enumeration control");
    }
}
