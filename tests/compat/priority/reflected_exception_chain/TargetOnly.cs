using System;
using System.Reflection;
using Remote;

public static class TargetOnly
{
    public static int Minimal(int x)
    {
        try { typeof(Emitter).GetMethod(nameof(Emitter.Chain))!.Invoke(new Emitter(), new object[] { 1 }); }
        catch (TargetInvocationException) { return x ^ 17; }
        return -1;
    }

    public static void Main()
    {
        Console.Write("TargetOnly\tMinimal");
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue }) Console.Write("\t" + Minimal(x));
        Console.WriteLine();
    }
}
