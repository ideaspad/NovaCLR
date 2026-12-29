using System;
using System.Collections.Generic;

internal static class ListInsertOracle
{
    private static int Item(int position) => unchecked((position * 16777619) ^ int.MinValue ^ 0x761ab38);

    private static void Case(int kind, int count, int capacity, int index, int extra)
    {
        var receiver = new List<int>(capacity);
        for (int i = 0; i < count; ++i) receiver.Add(Item(i));
        var input = new int[extra];
        for (int i = 0; i < input.Length; ++i) input[i] = ~Item(i);
        var before = receiver.GetEnumerator();
        bool changed = false;
        int error = 0;
        try
        {
            if (kind == 0) receiver.Insert(index, ~Item(count));
            else if (kind == 1) receiver.InsertRange(index, receiver);
            else if (kind == 2) receiver.InsertRange(index, new List<int>(input));
            else if (kind == 3) receiver.InsertRange(index, input);
            else receiver.InsertRange(index, null);
        }
        catch (ArgumentOutOfRangeException e) when (e.ParamName == "index") { error = 1; }
        catch (ArgumentNullException e) when (e.ParamName == "collection") { error = 2; }
        try { before.MoveNext(); } catch (InvalidOperationException) { changed = true; }
        Console.WriteLine($"{kind} {count} {capacity} {index} {extra} {error} {(changed ? 1 : 0)} " +
            $"{receiver.Capacity} {receiver.Count} " + string.Join(" ", receiver));
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] boundaries = [0, 1, 2, 3, 4, 5, 7, 8, 9, 11, 12, 13, 15, 16, 17, 31, 32, 33,
            63, 64, 65, 79, 80, 81, 127, 128, 129, 255, 256, 257, 511, 512, 513, 1024, 4096];
        foreach (int count in boundaries)
        {
            foreach (int index in new SortedSet<int> { 0, count / 2, count })
            {
                foreach (int capacity in new[] { count, 2 * count + 8 })
                {
                    Case(0, count, capacity, index, 0);
                    Case(1, count, capacity, index, 0);
                    Case(2, count, capacity, index, count);
                    Case(3, count, capacity, index, count);
                }
            }
            Case(2, 3, 8, 1, count);
            Case(3, 3, 8, 1, count);
            Case(2, 9, 32, 1, count);
            Case(3, 9, 32, 1, count);
        }
        foreach (int index in new[] { int.MinValue, -1, 0, 3, 4, int.MaxValue })
            for (int kind = 0; kind <= 4; ++kind) Case(kind, 3, 4, index, 2);
    }
}
