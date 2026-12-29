using System;
using Kiosk;

internal static class Reference
{
    private static readonly int[] Jobs = [
        4, 2,           // open a shift
        5, 3,           // already posted when the next job fails
        int.MaxValue, 2,
        7, 4,           // still pending at the fault
        2, 3,           // corrected job
        11, 1           // final independent job
    ];

    private static int Run(int index) => Quota.Charge(Jobs[2 * index], Jobs[2 * index + 1]);

    private static void Fail()
    {
        try
        {
            Run(2);
        }
        catch (OverflowException)
        {
            return;
        }
        throw new InvalidOperationException("Expected an overlarge print job to fail.");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        for (int i = 0; i < Jobs.Length; i += 2)
            Console.WriteLine($"{Jobs[i]} {Jobs[i + 1]}");

        int opening = Quota.Read();
        int first = Run(0);
        Run(1);
        Fail();
        int posted = Quota.Read();
        int corrected = Run(4);
        int pending = Run(3);
        Fail();
        int retained = Quota.Read();
        int last = Run(5);
        Console.WriteLine($"{opening}\t{first}\t{posted}\t{corrected}\t{pending}\t{retained}\t{last}");
    }
}
