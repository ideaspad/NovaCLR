using System;
using System.Buffers;

public static class Binary32Cases
{
    public static int WriterGrowth(int x)
    {
        var writer = new ArrayBufferWriter<int>(3);
        Span<int> initial = writer.GetSpan();
        initial[0] = x;
        initial[1] = 19;
        writer.Advance(2);
        var first = writer.WrittenMemory;
        var second = writer.GetMemory(7);
        var view = second.Span;
        view[0] = x + 11;
        writer.Advance(1);
        initial[0] = 73;
        GC.Collect();
        int hash = writer.Capacity * 71 + writer.FreeCapacity * 31 + writer.WrittenCount;
        var written = writer.WrittenSpan;
        hash = hash * 31 + written[0] + written[1] * 13 + written[2] * 17;
        return hash * 31 + first.Span[0] + initial[0];
    }

    public static int ResetAndClear(int x)
    {
        var writer = new ArrayBufferWriter<int>();
        int hash = writer.Capacity;
        var region = writer.GetSpan(0);
        region[0] = x;
        region[1] = 44;
        writer.Advance(2);
        writer.ResetWrittenCount();
        hash = hash * 31 + region[0] + region[1] + writer.WrittenCount;
        writer.Advance(1);
        writer.Clear();
        return hash * 31 + region[0] + region[1] * 19 + writer.FreeCapacity;
    }

    public static int WriteInterface(int x)
    {
        var writer = new ArrayBufferWriter<int>(4);
        IBufferWriter<int> target = writer;
        var a = target.GetSpan(1);
        a[0] = x;
        target.Advance(1);
        var b = target.GetMemory(1);
        b.Span[0] = x + 7;
        target.Advance(1);
        var items = new int[3];
        items[0] = x;
        items[1] = 17;
        items[2] = 23;
        BuffersExtensions.Write<int>(target, new ReadOnlySpan<int>(items));
        return writer.WrittenCount * 31 + writer.WrittenSpan[1] + writer.WrittenSpan[4] + writer.Capacity;
    }

    public static int ByteWriter(int x)
    {
        var writer = new ArrayBufferWriter<byte>(2);
        var span = writer.GetSpan(2);
        span[0] = (byte)x;
        span[1] = (byte)(x + 1);
        writer.Advance(2);
        ReadOnlySpan<byte> next = writer.WrittenSpan;
        writer.Write(next);
        var view = writer.WrittenMemory.Span;
        int hash = view[0] + view[1] * 31 + view[2] * 17 + view[3] * 23;
        writer.Clear();
        return hash * 31 + view[1] + writer.FreeCapacity;
    }

    public static int PoolInt(int x)
    {
        var pool = ArrayPool<int>.Create(64, 2);
        int[] item = pool.Rent(17);
        item[0] = x;
        pool.Return(item, false);
        GC.Collect();
        var saved = pool.Rent(17);
        int hash = saved[0] + saved.Length * 13 + (item == saved ? 1 : 0);
        saved[0] = 71;
        pool.Return(saved, true);
        var cleared = pool.Rent(17);
        return hash * 31 + cleared[0] + pool.Rent(128).Length + pool.Rent(0).Length;
    }

    public static int PoolByte(int x)
    {
        var shared = ArrayPool<byte>.Shared;
        byte[] rented = shared.Rent(3);
        rented[1] = (byte)x;
        shared.Return(rented);
        var reused = ArrayPool<byte>.Shared.Rent(4);
        int hash = reused.Length * 7 + reused[1] + (reused == rented ? 1 : 0);
        var local = ArrayPool<byte>.Create();
        var item = local.Rent(33);
        item[0] = 99;
        local.Return(item, true);
        return hash * 31 + local.Rent(33)[0] + item.Length;
    }

    public static int WriterFailures(int x)
    {
        var writer = new ArrayBufferWriter<int>(2);
        int hash = 0;
        try { writer.Advance(-1); }
        catch (ArgumentOutOfRangeException) { hash += 1; }
        catch (ArgumentException) { hash += 2; }
        try { writer.Advance(3); }
        catch (InvalidOperationException) { hash += 4; }
        try { writer.GetSpan(-1); }
        catch (ArgumentOutOfRangeException) { hash += 8; }
        catch (ArgumentException) { hash += 16; }
        try { writer = new ArrayBufferWriter<int>(0); }
        catch (ArgumentOutOfRangeException) { hash += 32; }
        catch (ArgumentException) { hash += 64; }
        return hash * 31 + writer.Capacity + x;
    }

    public static int PoolFailures(int x)
    {
        var pool = ArrayPool<int>.Create();
        int hash = 0;
        try { pool.Return(new int[3]); }
        catch (ArgumentException) { hash += 1; }
        try { pool.Rent(-1); }
        catch (ArgumentOutOfRangeException) { hash += 2; }
        try { pool.Return(null); }
        catch (ArgumentNullException) { hash += 4; }
        try { pool = ArrayPool<int>.Create(0, 1); }
        catch (ArgumentOutOfRangeException) { hash += 8; }
        return hash * 31 + x;
    }
}

public static class ByteSequence32Cases
{

    public static int SequenceMemory(int x)
    {
        byte[] data = new byte[12];
        data[1] = (byte)x;
        data[4] = 83;
        var sequence = new ReadOnlySequence<byte>(data, 1, 8);
        var position = sequence.GetPosition(3);
        var end = sequence.GetPosition(2, position);
        int hash = position.GetInteger() + (int)sequence.GetOffset(end) * 11;
        hash = hash * 31 + (sequence.Start.Equals(position) ? 1 : 0) + sequence.End.GetInteger();
        hash = hash * 31 + (sequence.IsEmpty ? 1 : 0) + (sequence.IsSingleSegment ? 2 : 0);
        hash = hash * 31 + sequence.FirstSpan[0] + sequence.First.Span[3];
        var fromMemory = new ReadOnlySequence<byte>(sequence.First);
        return hash * 31 + (int)fromMemory.Length + (int)sequence.Length;
    }

    public static int SequenceSlices(int x)
    {
        byte[] data = new byte[9];
        data[1] = (byte)x;
        data[2] = 19;
        var sequence = new ReadOnlySequence<byte>(data);
        var a = sequence.GetPosition(1);
        var b = sequence.GetPosition(6);
        int hash = sequence.Slice(1L).FirstSpan[0];
        hash = hash * 31 + sequence.Slice(a).FirstSpan[1];
        hash = hash * 31 + (int)sequence.Slice(1, 3).Length;
        hash = hash * 31 + (int)sequence.Slice(2, b).Length;
        hash = hash * 31 + sequence.Slice(1L, 2L).FirstSpan[0];
        hash = hash * 31 + sequence.Slice(2L, b).FirstSpan[0];
        hash = hash * 31 + (int)sequence.Slice(a, 1).Length;
        hash = hash * 31 + (int)sequence.Slice(a, 4L).Length;
        return hash * 31 + (int)sequence.Slice(a, b).Length;
    }

    public static int Enumerate(int x)
    {
        var data = new byte[5];
        data[3] = (byte)x;
        var sequence = new ReadOnlySequence<byte>(data);
        var iterator = sequence.GetEnumerator();
        if (!iterator.MoveNext()) return -1;
        int hash = iterator.Current.Span[3];
        if (iterator.MoveNext()) return -2;
        var other = new ReadOnlySequence<byte>.Enumerator(in sequence);
        if (other.MoveNext()) hash += other.Current.Length * 31;
        SequencePosition start = sequence.Start;
        if (!sequence.TryGet(ref start, out var memory)) return -3;
        hash = hash * 31 + memory.Span[3] + start.GetInteger();
        return hash * 31 + (sequence.TryGet(ref start, out _) ? 1 : 0);
    }

    public static int ReaderAdvance(int x)
    {
        var data = new byte[8];
        data[2] = 1;
        data[3] = 1;
        data[4] = 3;
        data[5] = (byte)x;
        var sequence = new ReadOnlySequence<byte>(data, 2, 5);
        var reader = new SequenceReader<byte>(sequence);
        int hash = (int)reader.AdvancePast((byte)1);
        hash = hash * 31 + (int)reader.Consumed + (int)reader.Remaining + reader.Position.GetInteger();
        hash = hash * 31 + reader.CurrentSpanIndex + reader.CurrentSpan[2] + reader.UnreadSpan[1];
        hash = hash * 31 + (int)reader.Sequence.Length + (int)reader.UnreadSequence.Length;
        reader.Advance(1);
        var copy = reader;
        reader.Rewind(2);
        hash = hash * 31 + (int)reader.Consumed + copy.UnreadSpan[0];
        reader.AdvanceToEnd();
        hash = hash * 31 + (int)reader.Length + (reader.End ? 1 : 0) + reader.CurrentSpanIndex;
        return hash * 31 + reader.CurrentSpan.Length + (int)reader.Remaining;
    }

    public static int ReaderSearch(int x)
    {
        var data = new byte[9];
        data[0] = 1;
        data[1] = 2;
        data[2] = 3;
        data[4] = 4;
        data[5] = (byte)x;
        var reader = new SequenceReader<byte>(new ReadOnlySequence<byte>(data));
        var terms = new byte[2];
        terms[0] = 2;
        terms[1] = 3;
        ReadOnlySpan<byte> set = terms;
        int hash = reader.IsNext((byte)1, true) ? 1 : 0;
        hash = hash * 31 + (reader.IsNext(set, false) ? 2 : 0);
        hash = hash * 31 + (int)reader.AdvancePastAny(set);
        hash = hash * 31 + (reader.TryAdvanceTo((byte)4, true) ? 4 : 0);
        hash = hash * 31 + (int)reader.Consumed;
        reader.Rewind(5);
        hash = hash * 31 + (reader.TryAdvanceToAny(set, false) ? 8 : 0);
        hash = hash * 31 + (int)reader.AdvancePastAny(2, 3);
        hash = hash * 31 + (int)reader.AdvancePastAny(0, 4, 5);
        reader.Rewind(reader.Consumed);
        hash = hash * 31 + (int)reader.AdvancePastAny(0, 1, 2, 3);
        var target = new byte[3];
        Span<byte> dest = target;
        return hash * 31 + (reader.TryCopyTo(dest) ? target[1] : -1);
    }

    public static int ReaderOutput(int x)
    {
        var data = new byte[5];
        data[0] = (byte)x;
        data[1] = 44;
        data[2] = 93;
        var reader = new SequenceReader<byte>(new ReadOnlySequence<byte>(data));
        if (!reader.TryPeek(out byte peek) || !reader.TryPeek(2, out byte second)) return -1;
        if (!reader.TryRead(out byte actual)) return -2;
        if (!reader.TryReadExact(2, out var part)) return -3;
        if (reader.TryReadExact(3, out var missing)) return -4;
        return peek * 31 + second + actual + part.FirstSpan[0] + (int)missing.Length + (int)reader.Consumed;
    }

    public static int ReaderEndian(int x)
    {
        var data = new byte[12];
        data[0] = (byte)x;
        data[1] = 133;
        data[2] = 199;
        data[3] = 32;
        var reader = new SequenceReader<byte>(new ReadOnlySequence<byte>(data));
        if (!reader.TryReadBigEndian(out int first)) return -1;
        reader.Rewind(4);
        if (!reader.TryReadLittleEndian(out int little)) return -2;
        reader.Rewind(4);
        if (!reader.TryReadBigEndian(out short small)) return -3;
        reader.Rewind(2);
        if (!reader.TryReadLittleEndian(out short reverse)) return -4;
        reader.Rewind(2);
        if (!reader.TryReadBigEndian(out long large)) return -5;
        reader.Rewind(8);
        if (!reader.TryReadLittleEndian(out long other)) return -6;
        return first + little + small + reverse + (int)(large >> 32) + (int)other;
    }

    public static int ReaderDelimiters(int x)
    {
        var data = new byte[9];
        data[0] = 1;
        data[1] = 2;
        data[2] = 3;
        data[3] = 2;
        data[4] = 4;
        data[5] = (byte)x;
        ReadOnlySpan<byte> all = data;
        var delimiter = all.Slice(2, 2);
        var reader = new SequenceReader<byte>(new ReadOnlySequence<byte>(data));
        if (!reader.TryReadTo(out ReadOnlySequence<byte> prefix, (byte)3)) return -1;
        int hash = prefix.FirstSpan[0] + (int)prefix.Length;
        reader.Rewind(reader.Consumed);
        if (!reader.TryReadTo(out ReadOnlySpan<byte> part, (byte)3)) return -2;
        hash = hash * 31 + part.Length;
        reader.Rewind(reader.Consumed);
        if (!reader.TryReadTo(out prefix, delimiter, false)) return -3;
        hash = hash * 31 + (int)prefix.Length;
        if (!reader.TryReadTo(out part, delimiter)) return -4;
        hash = hash * 31 + part.Length + (int)reader.Consumed;
        reader.Rewind(reader.Consumed);
        if (!reader.TryReadToAny(out prefix, delimiter)) return -5;
        hash = hash * 31 + prefix.FirstSpan[0];
        if (!reader.TryReadToAny(out part, delimiter, false)) return -6;
        hash = hash * 31 + (int)reader.Consumed + part.Length;
        reader.Rewind(reader.Consumed);
        if (!reader.TryReadTo(out prefix, (byte)2, (byte)1)) return -7;
        hash = hash * 31 + (int)prefix.Length;
        reader.Rewind(reader.Consumed);
        if (!reader.TryReadTo(out part, (byte)2, (byte)1)) return -8;
        return hash * 31 + part.Length + reader.UnreadSpan[1];
    }

    public static int SequenceCopy(int x)
    {
        byte[] data = new byte[6];
        data[1] = (byte)x;
        data[2] = 13;
        var part = new ReadOnlySequence<byte>(data, 1, 3);
        byte[] array = part.ToArray();
        Span<byte> dest = data;
        part.CopyTo(dest.Slice(2, 3));
        return array[0] * 7 + array[1] * 11 + data[2] * 17 + data[3];
    }

    public static int SequenceBounds(int x)
    {
        var seq = new ReadOnlySequence<byte>(new byte[4]);
        var reader = new SequenceReader<byte>(seq);
        int hash = 0;
        try { reader.Advance(5); }
        catch (ArgumentOutOfRangeException) { hash += 1; }
        hash += (int)reader.Consumed * 7;
        try { reader.Rewind(8); }
        catch (ArgumentOutOfRangeException) { hash += 32; }
        try { seq.GetPosition(-1); }
        catch (ArgumentOutOfRangeException) { hash += 64; }
        try { seq.Slice(0, 6); }
        catch (ArgumentOutOfRangeException) { hash += 128; }
        return hash * 31 + x;
    }

    public static int AdvanceAndFinish(int x)
    {
        var data = new byte[4];
        var reader = new SequenceReader<byte>(new ReadOnlySequence<byte>(data));
        if (x == 1) reader.AdvanceToEnd();
        else if (x == 0) reader.Advance(4);
        else if (x == -1) { while (reader.TryRead(out _)) { } }
        else if (x < 0) reader.AdvancePast((byte)0);
        else reader.TryReadExact(4, out _);
        return reader.CurrentSpan.Length * 100 + reader.CurrentSpanIndex * 10 + reader.Position.GetInteger();
    }

    public static int WriterErrorNames(int x)
    {
        var writer = new ArrayBufferWriter<int>();
        try
        {
            if (x == 0) writer.Advance(-1);
            if (x == 1) writer.GetMemory(-1);
            if (x == -1) writer = new ArrayBufferWriter<int>(-1);
            if (x < 0) ArrayPool<int>.Shared.Rent(-1);
            if (x > 0) ArrayPool<int>.Create(-3, 1);
            return 0;
        }
        catch (ArgumentException ex)
        {
            return ex.ParamName switch
            {
                null => 1,
                "count" => 2,
                "sizeHint" => 3,
                "initialCapacity" => 4,
                "minimumLength" => 5,
                "maxArrayLength" => 6,
                _ => 7
            };
        }
    }

    public static int WriteSizes(int x)
    {
        var writer = new ArrayBufferWriter<int>(2);
        writer.Advance(1);
        var n = x == 0 ? 0 : x == 1 ? 2 : x == -1 ? 8 : x > 0 ? 14 : 512;
        BuffersExtensions.Write<int>(writer, new ReadOnlySpan<int>(new int[n]));
        return writer.Capacity;
    }

    public static int PoolSizes(int x)
    {
        var pool = ArrayPool<int>.Create(50, 1);
        int n = x == 0 ? 1 : x == 1 ? 16 : x == -1 ? 32 : x > 0 ? 50 : 69;
        var a = pool.Rent(n);
        var b = pool.Rent(n);
        var c = pool.Rent(n);
        return a.Length * 10000 + b.Length * 100 + c.Length;
    }
}
