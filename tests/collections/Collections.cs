using System;
using System.Collections.Generic;

public static class Cases
{
    private const string Text = "A\u0000中\U0001F600B";

    public static int ListAt(int index) => new List<int>(4) { 31, -2, 8, 901 }[index];
    public static int Lookup(int key) => new Dictionary<int, int>(4)
    {
        { 0, 31 }, { 28, -2 }, { 7, 8 }, { -1, 901 }
    }[key];
    public static int Duplicate(int key) => new Dictionary<int, int>(3)
    {
        { key, 31 }, { key, -2 }
    }[key];

    public static int At(int index) => Text[index];

    public static int Scan(int seed)
    {
        int sum = seed;
        for (int i = 0; i < Text.Length; ++i)
            sum = unchecked(sum * 31 + Text[i]);
        return sum;
    }

    public static int Unsupported(int index) => new List<long>(2) { 4, 5 }[index] == 4 ? 1 : 0;
}

public static class Program
{
    private static void Observe(Func<int, int> operation, params int[] inputs)
    {
        foreach (int input in inputs)
        {
            try
            {
                Console.Write($"{operation(input)} ");
            }
            catch (Exception e)
            {
                Console.Write($"{e.GetType().FullName} ");
            }
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        Observe(Cases.ListAt, 0, 1, 2, 3, -1, 4);
        Observe(Cases.Lookup, 0, 28, 7, -1, 13);
        Observe(Cases.Duplicate, 4);
        Observe(Cases.At, 0, 1, 2, 3, 4, 5, -1, 6);
        Observe(Cases.Scan, 0, 97, -1);
    }
}
