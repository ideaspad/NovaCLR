using System;
using Storage;

public static class FieldCases
{
    public static int ClosedFields(int x)
    {
        var number = new Box<int>(x);
        var text = new Box<string>("same field");
        GC.Collect();
        return number.Read() ^ text.Read().Length;
    }

    public static void Main()
    {
        Console.Write("FieldCases\tClosedFields");
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + ClosedFields(input));
        Console.WriteLine();
    }
}
