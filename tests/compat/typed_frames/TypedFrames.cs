using System;
using System.Globalization;

public static class FrameScope<T>
{
    public static U Select<U>(T left, U right) => right;
}

public static partial class TypedFrames
{
    private static void Update(ref int result, string? label, int[] cells, long wide, float small, double large)
    {
        result += (label == null ? 17 : label.Length) + cells[0];
        result += (int)(wide >> 32) + (int)small - (int)large;
    }

    public static int Run(int input)
    {
        int result = input;
        int[] cells = new int[1];
        cells[0] = input ^ 0x35;
        Update(ref result, input < 0 ? null : "typed", cells,
            (long)input << 32, input & 7, (input & 15) * 0.75);
        return FrameScope<int>.Select<int>(input, result);
    }

    private static nint Echo(nint value) => value;
    private static long KeepWide(long value) => value;

    private struct NativeFields
    {
        public nint Signed;
        public nuint Unsigned;
        public int Mask;
        public long Wide;
        public ulong Bits;
    }

    private static int NativeField(int input)
    {
        NativeFields fields;
        fields.Signed = input;
        fields.Unsigned = (nuint)(input & 255);
        fields.Mask = (input & 255) ^ 53;
        fields.Wide = (long)input << 32;
        fields.Bits = (ulong)(uint)(input ^ 53) << 32;
        return (int)fields.Signed ^ (int)fields.Unsigned ^ fields.Mask
             ^ (int)(fields.Wide >> 32) ^ (int)(fields.Bits >> 32);
    }

    private static long NativeApi(int input)
    {
        nint adjusted = IntPtr.Add(new IntPtr(input), 1) + IntPtr.Zero;
        nint quotient = nint.DivRem(adjusted, 3).Item1;
        return quotient.ToInt64();
    }

    public static int Native(int input)
    {
        nint local = NativeField(input);
        if ((input & 1) != 0)
        {
            local = Echo(local);
        }
        return (int)local ^ (int)(KeepWide(input + 4294967311L) >> 32) ^ (int)NativeApi(input);
    }

    // Keep the signed, unsigned and native declarations available to the
    // verifier tests even when their evaluation slots have equal widths.
    private static int Weigh(long left, long right, ulong mask, nint offset) =>
        unchecked((int)(left * 5 + right) ^ (int)mask ^ (int)offset);

    public static int WideJoin(int input)
    {
        long left = input ^ 13, right = input ^ 47;
        ref long selected = ref (input < 0 ? ref left : ref right);
        selected = unchecked(selected + 3);
        return Weigh(left, right, unchecked((uint)input), input >> 2);
    }

    public static int UnsignedJoin(int input)
    {
        ulong left = unchecked((uint)input), right = unchecked((uint)(input ^ 47));
        ref ulong selected = ref ((input & 1) == 0 ? ref right : ref left);
        selected = unchecked(selected + 7);
        return unchecked((int)(left * 3 + right));
    }

    public static int SingleJoin(int input)
    {
        float left = (input & 255) + 0.25f, right = (input & 31) - 0.75f;
        ref float selected = ref ((input & 1) == 0 ? ref right : ref left);
        selected -= 2.5f;
        return (int)(left * 8 + right * 4);
    }

    public static int DoubleJoin(int input)
    {
        double left = input, right = input ^ 47;
        ref double selected = ref (input < 0 ? ref left : ref right);
        selected += 0.5;
        return (int)((left - right) * 2);
    }

    public static int Cleanup(int input)
    {
        int result = input;
        int[] bonus = { input ^ 3 };
        try
        {
            result = 48 / (input & 3);
        }
        catch (DivideByZeroException)
        {
            GC.Collect();
            result = 31;
        }
        finally
        {
            GC.Collect();
            result += bonus[0] ^ input;
        }
        return result;
    }

    public sealed class Counter
    {
        public int Value;
        public int Add(int delta) => Value + delta;
    }

    public static int Instance(int input)
    {
        var counter = new Counter { Value = input };
        return counter.Add(9);
    }

    public struct Payload
    {
        public int[] Cells;
        public int Bias;
    }

    public struct Offset
    {
        public int Value;
    }

    private static Payload CreatePayload(int input)
    {
        Payload item;
        item.Cells = new[] { input < 0 ? 1 : 4 };
        item.Bias = input;
        return item;
    }

    private static int Score(Payload item, Offset offset, int bit) =>
        item.Cells[0] + item.Bias + offset.Value + bit;

    public static int Aggregate(int input)
    {
        Offset offset;
        offset.Value = input & 6;
        // During Collect the array is reachable only through a returned value on the stack.
        return Score(CreatePayload(input), offset, Collect(input));
    }

    private static int Collect(int input)
    {
        GC.Collect();
        return input & 1;
    }

    private static int Read(int[] cells, int delta) => checked(cells[0] + (delta == 0 ? 2 : 0));

    // The caller has already pushed its first argument when Collect runs.
    public static int Suspended(int input) => Read(new[] { input }, Collect(input));

    private static int InteriorValue(ref int value, int delta) => unchecked(value - delta);

    public static int Interior(int input) => InteriorValue(ref (new[] { input })[0], Collect(input));

    private static int Fold(int seed, __arglist)
    {
        var cursor = new ArgIterator(__arglist);
        int[] cells = { seed };
        GC.Collect();
        int result = cells[0];
        while (cursor.GetRemainingCount() > 0)
        {
            result = unchecked(31 * result + __refvalue(cursor.GetNextArg(), int));
        }
        // Keep this array in a real local after Fold's optional argument slots.
        return unchecked(result + (cells[0] ^ 0x55));
    }

    public static int Varargs(int input)
    {
        return (input & 1) == 0 ? Fold(input, __arglist()) : Fold(input, __arglist(13, input, -7));
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.Error.WriteLine($"Microsoft.NETCore.App {Environment.Version} {IntPtr.Size * 8}-bit");
        if (UnsupportedArray(5) != 5 || UnsupportedView(7) != 7)
        {
            throw new InvalidOperationException("Expected null containers through generic calls");
        }
        try
        {
            _ = Suspended(int.MaxValue - 1);
            throw new InvalidOperationException("Expected checked addition to overflow");
        }
        catch (OverflowException error)
        {
            Console.Error.WriteLine(error.GetType().FullName);
        }
        foreach (int input in new[] { int.MinValue, -19, -1, 0, 1, 2, 7, int.MaxValue })
        {
            Console.WriteLine($"Run\t{input}\t{Run(input)}");
            Console.WriteLine($"Native\t{input}\t{Native(input)}");
            Console.WriteLine($"WideJoin\t{input}\t{WideJoin(input)}");
            Console.WriteLine($"UnsignedJoin\t{input}\t{UnsignedJoin(input)}");
            Console.WriteLine($"SingleJoin\t{input}\t{SingleJoin(input)}");
            Console.WriteLine($"DoubleJoin\t{input}\t{DoubleJoin(input)}");
            Console.WriteLine($"Cleanup\t{input}\t{Cleanup(input)}");
            Console.WriteLine($"Instance\t{input}\t{Instance(input)}");
            Console.WriteLine($"Aggregate\t{input}\t{Aggregate(input)}");
            Console.WriteLine($"Suspended\t{input}\t{Suspended(input)}");
            Console.WriteLine($"Interior\t{input}\t{Interior(input)}");
            Console.WriteLine($"Sequences\t{input}\t{Sequences(input)}");
            Console.WriteLine($"Adapt\t{input}\t{Adapt(input)}");
            Console.WriteLine($"ContextViews\t{input}\t{ContextViews(input)}");
            Console.WriteLine($"SuspendedViews\t{input}\t{SuspendedViews(input)}");
            if (OperatingSystem.IsWindows())
            {
                Console.WriteLine($"Varargs\t{input}\t{Varargs(input)}");
            }
        }
    }
}
