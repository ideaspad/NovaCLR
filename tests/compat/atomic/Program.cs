using System;
using System.Globalization;
using System.Threading;

static class Program
{
    static void Sample32(int initial, int operand, int comparand)
    {
        int value = initial;
        void Row(string name, int returned)
        {
            Console.WriteLine($"32 {name} {initial} {operand} {comparand} {returned} {value}");
            value = initial;
        }

        Row("add", Interlocked.Add(ref value, operand));
        Row("inc", Interlocked.Increment(ref value));
        Row("dec", Interlocked.Decrement(ref value));
        Row("exchange", Interlocked.Exchange(ref value, operand));
        Row("cas", Interlocked.CompareExchange(ref value, operand, comparand));
        Row("and", Interlocked.And(ref value, operand));
        Row("or", Interlocked.Or(ref value, operand));
        Row("read", Volatile.Read(ref value));
        Volatile.Write(ref value, operand);
        Row("write", 0);
    }

    static void Sample64(long initial, long operand, long comparand)
    {
        long value = initial;
        void Row(string name, long returned)
        {
            Console.WriteLine($"64 {name} {initial} {operand} {comparand} {returned} {value}");
            value = initial;
        }

        Row("add", Interlocked.Add(ref value, operand));
        Row("inc", Interlocked.Increment(ref value));
        Row("dec", Interlocked.Decrement(ref value));
        Row("exchange", Interlocked.Exchange(ref value, operand));
        Row("cas", Interlocked.CompareExchange(ref value, operand, comparand));
        Row("and", Interlocked.And(ref value, operand));
        Row("or", Interlocked.Or(ref value, operand));
        Row("atomic_read", Interlocked.Read(ref value));
        Row("read", Volatile.Read(ref value));
        Volatile.Write(ref value, operand);
        Row("write", 0);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        long[] inputs = [0, 1, -1, 2, -2, int.MinValue, int.MaxValue, long.MinValue,
            long.MaxValue, 0x5555555555555555L, unchecked((long)0xAAAAAAAAAAAAAAAAUL),
            0x100000000L, -0x100000001L];
        foreach (long initial in inputs)
        {
            foreach (long operand in inputs)
            {
                foreach (long comparand in new[] { initial, ~initial })
                {
                    Sample32(unchecked((int)initial), unchecked((int)operand), unchecked((int)comparand));
                    Sample64(initial, operand, comparand);
                }
            }
        }
    }
}
