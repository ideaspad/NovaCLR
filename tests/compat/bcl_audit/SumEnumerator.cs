#if SUM_ENUMERATOR
using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;

// Keep the source opaque to TryGetSpan. Record the actual calls made by LINQ,
// including cleanup after an exception inside the checked addition.
sealed class SumEnumerator : IEnumerable<int>, IEnumerator<int>
{
    readonly int[] data;
    int opens, moves, reads, closes;

    SumEnumerator(int[] values) => data = values;
    public IEnumerator<int> GetEnumerator()
    {
        opens++;
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() => ++moves <= data.Length;
    public int Current
    {
        get
        {
            reads++;
            return data[moves - 1];
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() => closes++;

    static void Main()
    {
        Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
        Console.Error.WriteLine(typeof(int).Assembly.Location);
        while (Console.ReadLine() is string line)
        {
            var fields = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            var values = Array.ConvertAll(fields[1..], int.Parse);
            if (values.Length != int.Parse(fields[0])) throw new FormatException();
            var source = new SumEnumerator(values);
            string result;
            try
            {
                result = $"ok\t{source.Sum()}";
            }
            catch (OverflowException)
            {
                result = "overflow\t-";
            }
            Console.WriteLine($"{result}\t{source.opens}\t{source.moves}\t{source.reads}\t{source.closes}");
        }
    }
}
#endif
