using System;
using System.Runtime.CompilerServices;

public static class ActiveArgs
{
    public static int Fetch(int x) => Read(__arglist(x, 3));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(__arglist)
    {
        var cursor = new ArgIterator(__arglist);
        if (cursor.GetRemainingCount() != 2 ||
            Type.GetTypeFromHandle(cursor.GetNextArgType()) != typeof(int)) return 101;
        int left = __refvalue(cursor.GetNextArg(), int);
        if (cursor.GetRemainingCount() != 1) return 102;
        int right = __refvalue(cursor.GetNextArg(), int);
        if (cursor.GetRemainingCount() != 0) return 103;
        cursor.End();
        return unchecked(left + right);
    }

    public static int Control(int x) => unchecked(x + 3);
}

internal static class Oracle
{
    public static int Main()
    {
        if (Environment.Version.ToString() != "10.0.14") return 1;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        int[] result = Array.ConvertAll(inputs, ActiveArgs.Fetch);
        for (int i = 0; i < inputs.Length; i++)
            if (result[i] != ActiveArgs.Control(inputs[i])) return 2;
        Console.WriteLine(string.Join("\t", result));
        return 0;
    }
}
