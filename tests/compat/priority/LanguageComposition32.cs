using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq.Expressions;
using System.Numerics;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

internal static class LanguageValues32
{
    extension(ReadOnlySpan<byte> data)
    {
        public int Fold => BinaryPrimitives.ReadInt32LittleEndian(data) ^ data[^1];
    }

    extension(int n)
    {
        public int Flip => n ^ 0x572;
        public int Plus(int extra = 7) => n + extra;
    }
}

internal sealed partial class PartialAccumulator32
{
    public partial PartialAccumulator32(int seed);
    public partial event Action<int> Changed;
    public int Value
    {
        get;
        set
        {
            if (value != field)
            {
                field = value;
                handlers?.Invoke(value);
            }
        }
    }
    public void operator +=(int value) => Value += value.Flip;
    public void operator ++() => Value = Value.Plus();
}

internal sealed partial class PartialAccumulator32
{
    private Action<int> handlers;
    public partial PartialAccumulator32(int seed) => Value = seed;
    public partial event Action<int> Changed
    {
        add => handlers += value;
        remove => handlers -= value;
    }
}

public static class LanguageComposition32Cases
{
    private sealed class Observer
    {
        public int Calls;
        public int Total;
        public void Add(int item)
        {
            ++Calls;
            Total += item;
        }
    }

    public static int OperatorAndEvent(int x)
    {
        var state = new PartialAccumulator32(x);
        var observer = new Observer();
        state.Changed += observer.Add;
        state += x;
        state++;
        state.Value = state.Value;
        state.Changed -= observer.Add;
        state += 3;
        return observer.Total * 31 + observer.Calls + state.Value;
    }

    public static int NullAssignment(int x)
    {
        int count = 0;
        var observer = new Observer();
        var target = x > 0 ? null : new PartialAccumulator32(x);
        target?.Changed += observer.Add;
        target?.Value += (++count).Flip;
        target?.Changed -= observer.Add;
        target?.Value = ++count;
        return count + observer.Total + observer.Calls * 7;
    }

    public static int SpanAndRva(int x)
    {
        byte[] data = [1, 4, 9, 16, 25, 36, 49, 64, 81];
        data[x & 7] ^= (byte)x;
        return data.Fold + data.AsSpan(3, 5).Fold;
    }

    public static int ConditionalRectangular(int x)
    {
        int calls = 0;
        int[,] values = x == 1 ? null : new int[2, 3];
        values?[calls++, ++calls] = x.Flip + ++calls;
        return calls + (values == null ? 0 : values[0, 2]);
    }

    public static int CompiledProjection(int x)
    {
        Expression<Func<int, int>> project = item => (item * 3) ^ (item >> 1);
        var result = project.Compile((x & 1) == 0);
        return result(x).Flip;
    }

    public static int GenericName(int x) =>
        (x < 0 ? nameof(Dictionary<,>) : nameof(List<>)).Length + x.Plus(extra: 4);

    public static int CopyAndSlice(int x)
    {
        var first = ImmutableArray.Create(x, 4, 7, x ^ 17);
        var second = first.SetItem(x & 3, x.Flip);
        var data = second.AsSpan();
        return first[x & 3] + data[0] + data[1] + data[2] + data[3];
    }

    public static int ReadingBom(int x)
    {
        byte[] data = [239, 187, 191, 91, 49, 50, 51, 93];
        using var stream = new System.IO.MemoryStream(data);
        using var doc = JsonDocument.Parse(stream);
        return doc.RootElement[0].GetInt32() + x.Flip;
    }

    public static int StackAndFinally(int x)
    {
        int counter = 0;
        Span<byte> data = stackalloc byte[8];
        try
        {
            BinaryPrimitives.WriteInt32LittleEndian(data, x);
            data[^1] = 3;
            counter = data.Fold;
            if (x == 0) throw new ArgumentException();
        }
        catch (ArgumentException) when (x.Flip != 0) { counter += 9; }
        finally { ++counter; }
        return counter;
    }

    public static int ContextAndEvent(int x)
    {
        var state = new PartialAccumulator32(x);
        var observer = new Observer();
        state.Changed += observer.Add;
        using var source = new CancellationTokenSource();
        using var callback = source.Token.Register(() => state.Value = state.Value.Plus());
        source.Cancel();
        return observer.Calls * 13 + observer.Total;
    }

    public static int IntegerConversion(int x)
    {
        BigInteger value = (BigInteger)x * x + 11;
        Complex complex = (Complex)value;
        return ((BigInteger)complex == value ? 1 : -1) + (int)(value % 97);
    }

    private static async Task<int> Resume(int x)
    {
        int first = await Task.FromResult(x);
        await Task.Yield();
        return first.Flip;
    }

    public static int ResumeExtension(int x) => Resume(x).GetAwaiter().GetResult();
}
