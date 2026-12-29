using System;

public static class LocalOracle
{
    private static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };

    private static void Emit(string name, Func<int, int> fn)
    {
        Console.Write("LocalCases\t");
        Console.Write(name);
        for (int i = 0; i < Inputs.Length; ++i)
        {
            Console.Write('\t');
            Console.Write(fn(Inputs[i]));
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        Emit("InitAndRead", LocalCases.InitAndRead);
        Emit("StructInteriorRefAcrossGC", LocalCases.StructInteriorRefAcrossGC);
        Emit("StringVectorAndRef", LocalCases.StringVectorAndRef);
        Emit("ClassVectorAndRef", LocalCases.ClassVectorAndRef);
        Emit("ClosedVectorAndRef", LocalCases.ClosedVectorAndRef);
        Emit("ClosedHolderAndRef", LocalCases.ClosedHolderAndRef);
        Emit("FaultAndRecover", LocalCases.FaultAndRecover);
    }
}
