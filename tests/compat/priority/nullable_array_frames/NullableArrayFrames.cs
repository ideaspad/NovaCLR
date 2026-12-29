using System;

internal sealed class OptionalWorker
{
    private readonly int salt;

    internal OptionalWorker(int x)
    {
        salt = x;
    }

    internal OptionalWorker(long?[] values, int x)
    {
        salt = x;
        values[0] = NullableArrayFrames.Pack(x);
        GC.Collect();
        values[1] = NullableArrayFrames.Pack(~salt);
    }

    internal long?[] Fill(long?[] values, long? item)
    {
        values[1] = item;
        GC.Collect();
        return values;
    }

    internal long?[] Forward(long?[] values, long item)
    {
        long?[] alias = Fill(values, item);
        GC.Collect();
        alias[0] = NullableArrayFrames.Pack(salt);
        return alias;
    }

    internal long?[] Allocate(int count)
    {
        long?[] result = new long?[count];
        GC.Collect();
        return Forward(result, NullableArrayFrames.Pack(~salt));
    }

    internal long? Read(long?[] values, int index)
    {
        GC.Collect();
        return values[index];
    }

    internal long Consume(long?[] values, int index)
    {
        long? local = Read(values, index);
        GC.Collect();
        return local.Value;
    }

    internal int Small(int?[] values, int value)
    {
        values[1] = value;
        GC.Collect();
        return unchecked(values[0].GetValueOrDefault(salt) + values[1].Value);
    }

    internal long?[] Rebind(long?[] values, long next)
    {
        values[0] = next;
        values = new long?[2];
        GC.Collect();
        values[1] = ~next;
        return values;
    }

    internal long?[] Recursive(long?[] values, int depth)
    {
        if (depth == 0)
        {
            GC.Collect();
            return values;
        }
        values[depth - 1] = NullableArrayFrames.Pack(unchecked(salt + depth));
        long?[] result = Recursive(values, depth - 1);
        GC.Collect();
        return result;
    }

    internal long? ReadSmall(int?[] values, int index)
    {
        GC.Collect();
        return (long)values[index].Value;
    }

    internal long?[] Pair(long?[] first, long?[] second, long?[] other)
    {
        first[0] = NullableArrayFrames.Pack(salt);
        GC.Collect();
        other[0] = ~second[0].Value;
        second[1] = other[0];
        return first;
    }

    internal int ReadSalt() => salt;
}

public static class NullableArrayFrames
{
    internal static long Pack(int x) => unchecked(((long)x << 32) | (uint)~x);
    private static int Fold(long value) => unchecked((int)(value >> 32) * 16 + (int)value);

    private static long?[] StaticLayer(long?[] values, long item)
    {
        GC.Collect();
        values[1] = item;
        return values;
    }

    private static long?[] StaticForward(long?[] values, int x)
    {
        long?[] alias = StaticLayer(values, Pack(x));
        GC.Collect();
        alias[0] = Pack(~x);
        return alias;
    }

    public static int StaticControl(int x)
    {
        long?[] original = new long?[2];
        long?[] result = StaticForward(original, x);
        if (original[0].Value != Pack(~x) || result[1].Value != Pack(x)) return 31;
        return Fold(original[1].Value);
    }

    public static int Parameter(int x)
    {
        long?[] values = new long?[2];
        values[1] = Pack(x);
        var worker = new OptionalWorker(x);
        long? item = worker.Read(values, 1);
        return item.Value == Pack(x) ? Fold(item.Value) : 37;
    }

    public static int Return(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] original = new long?[2];
        long?[] alias = worker.Forward(original, Pack(~x));
        GC.Collect();
        if (alias[0].Value != Pack(x) || original[1].Value != Pack(~x)) return 41;
        alias[0] = null;
        return original[0].HasValue ? 43 : Fold(original[1].Value);
    }

    public static int Reassign(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] original = new long?[2];
        long?[] fresh = worker.Rebind(original, Pack(x));
        GC.Collect();
        if (original[1].HasValue || fresh[0].HasValue || fresh[1].Value != ~Pack(x)) return 47;
        return Fold(original[0].Value);
    }

    public static int Factory(int x)
    {
        long?[] result = new OptionalWorker(x).Allocate(3);
        GC.Collect();
        if (result[2].HasValue || result[1].Value != Pack(~x)) return 53;
        return Fold(result[0].Value);
    }

    public static int Constructor(int x)
    {
        long?[] result = new long?[2];
        var worker = new OptionalWorker(result, x);
        GC.Collect();
        if (result[0].Value != Pack(x) || result[1].Value != Pack(~x)) return 59;
        return worker.ReadSalt();
    }

    public static int Recursive(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] values = new long?[4];
        int collections = GC.CollectionCount(0);
        long?[] alias = worker.Recursive(values, 4);
        if (GC.CollectionCount(0) - collections < 5) return 89;
        for (int i = 0; i < alias.Length; i++)
            if (values[i].Value != Pack(unchecked(x + i + 1))) return 61;
        alias[0] = null;
        return values[0].HasValue ? 67 : Fold(values[3].Value);
    }

    public static int Recovery(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] values = new long?[2];
        int collections = GC.CollectionCount(0);
        try { return Fold(worker.Consume(values, 1)); }
        catch (InvalidOperationException)
        {
            worker.Fill(values, Pack(x));
            GC.Collect();
            long result = worker.Consume(values, 1);
            if (GC.CollectionCount(0) - collections < 6) return 97;
            return Fold(result);
        }
    }

    public static int Bounds(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] values = new long?[2];
        try { return Fold(worker.Consume(values, x < 0 ? -1 : 2)); }
        catch (IndexOutOfRangeException)
        {
            values[0] = Pack(~x);
            return Fold(worker.Consume(values, 0));
        }
    }

    public static int NullArray(int x)
    {
        var worker = new OptionalWorker(x);
        try { return Fold(worker.Consume(null, x)); }
        catch (NullReferenceException)
        {
            GC.Collect();
            return Fold(worker.Read(worker.Allocate(2), 0).Value);
        }
    }

    public static int Zero(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] values = new long?[2];
        worker.Fill(values, 0L);
        long? zero = worker.Read(values, 1);
        worker.Fill(values, null);
        if (!zero.HasValue || zero.Value != 0 || values[1].HasValue) return 71;
        return unchecked((int)values[1].GetValueOrDefault(73L) + worker.ReadSalt());
    }

    public static int Narrow(int x)
    {
        var worker = new OptionalWorker(x);
        int?[] values = new int?[2];
        return unchecked(worker.Small(values, x) + (int)worker.ReadSmall(values, 1).Value);
    }

    public static int Paired(int x)
    {
        var worker = new OptionalWorker(x);
        long?[] values = new long?[2];
        long?[] other = new long?[2];
        int collections = GC.CollectionCount(0);
        long?[] result = worker.Pair(values, values, other);
        if (GC.CollectionCount(0) == collections) return 101;
        GC.Collect();
        if (result[0].Value != Pack(x) || values[1].Value != ~Pack(x) || other[1].HasValue) return 83;
        other[0] = null;
        return Fold(result[1].Value);
    }
}
