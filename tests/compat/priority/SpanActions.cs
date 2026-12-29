#nullable disable
using System;
using System.Buffers;
using System.Buffers.Binary;

public static class SpanActionCases
{
    private sealed class Receiver
    {
        public int Total;

        public void Write(Span<char> destination, int state)
        {
            Total = unchecked(Total * 5 + destination.Length);
            destination.Fill((char)('A' + (state & 15)));
            destination[0] = '\ud83d';
        }

        public void Finish(Span<char> destination, int state)
        {
            Total = unchecked(Total * 11 + destination[0]);
            destination[1] = '\ude00';
            destination[2] = (char)(state & 0xffff);
        }

        public void Inspect(ReadOnlySpan<char> source, int state)
        {
            Total = unchecked(Total + source.Length * 13 + source[0] + source[1] + state);
        }

        public void Sum(ReadOnlySpan<int> values, int state)
        {
            Total = unchecked(state + values[0] * 7 + values[1]);
        }

        public void Check(ReadOnlySpan<byte> values, string state)
        {
            Total = BinaryPrimitives.ReadUInt16BigEndian(values) + state.Length;
        }
    }

    private static void Change(Span<int> values, int state)
    {
        values[0] = state;
        values[1] = unchecked(values[0] + values.Length);
    }

    private static void SetBytes(Span<byte> values, int state)
    {
        BinaryPrimitives.WriteUInt16LittleEndian(values, unchecked((ushort)state));
    }

    public static int IntegerSlice(int x)
    {
        var receiver = new Receiver();
        var write = new SpanAction<int, int>(Change);
        var read = new ReadOnlySpanAction<int, int>(receiver.Sum);
        int[] buffer = new int[4];
        buffer[0] = 19;
        Span<int> part = new Span<int>(buffer, 1, 2);
        write(part, x);
        read(part, x);
        return unchecked(receiver.Total + buffer[0] - buffer[3]);
    }

    public static int ByteView(int x)
    {
        var receiver = new Receiver();
        var write = new SpanAction<byte, int>(SetBytes);
        var read = new ReadOnlySpanAction<byte, string>(receiver.Check);
        byte[] buffer = new byte[2];
        write(buffer, x);
        read(buffer, "state");
        return receiver.Total + buffer[0] * 3 + buffer[1];
    }

    public static int CharacterView(int x)
    {
        var receiver = new Receiver();
        var write = new SpanAction<char, int>(receiver.Write);
        var read = new ReadOnlySpanAction<char, int>(receiver.Inspect);
        char[] buffer = new char[3];
        write(buffer, x);
        read(buffer, x);
        return receiver.Total ^ buffer[2];
    }

    public static int Create(int x)
    {
        var receiver = new Receiver();
        var write = new SpanAction<char, int>(receiver.Write);
        var finish = new SpanAction<char, int>(receiver.Finish);
        string result = string.Create(4, x, write + finish);
        return unchecked(receiver.Total + result[0] + result[1] + result[2] * 3 + result[3] + result.Length);
    }

    private static void CopyText(Span<char> destination, string state)
    {
        destination[0] = state[1];
        destination[1] = state[0];
    }

    private static void CopyObject(Span<char> destination, object state)
    {
        destination[0] = state == null ? 'a' : 'b';
    }

    private static void CopyReceiver(Span<char> destination, Receiver state)
    {
        destination[0] = (char)(state.Total & 0xffff);
        state.Total = unchecked(state.Total + 1);
    }

    public static int ReferenceStates(int x)
    {
        var receiver = new Receiver { Total = x };
        var text = string.Create(2, "ab", new SpanAction<char, string>(CopyText));
        var obj = string.Create<object>(1, x < 0 ? null : receiver, new SpanAction<char, object>(CopyObject));
        var typed = string.Create(1, receiver, new SpanAction<char, Receiver>(CopyReceiver));
        return unchecked(text[0] * 3 + text[1] + obj[0] + typed[0] + receiver.Total);
    }

    private static void Fail(Span<char> destination, int state)
    {
        destination[0] = 'x';
        throw new InvalidOperationException();
    }

    public static int CreateErrors(int x)
    {
        var receiver = new Receiver { Total = x };
        var write = new SpanAction<char, int>(receiver.Write);
        int flags = string.Create(0, x, write) == string.Empty && receiver.Total == x ? 1 : 0;
        try { string.Create(-1, x, write); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { string.Create(0, x, null); }
        catch (ArgumentNullException) { flags |= 4; }
        try { string.Create(-1, x, null); }
        catch (ArgumentNullException) { flags |= 8; }
        catch (ArgumentOutOfRangeException) { flags |= 16; }
        try { string.Create(3, x, new SpanAction<char, int>(Fail) + write); }
        catch (InvalidOperationException) { flags |= 32; }
        return receiver.Total ^ flags;
    }

    public static int AsyncErrors(int x)
    {
        var receiver = new Receiver();
        var write = new SpanAction<char, int>(receiver.Write);
        var read = new ReadOnlySpanAction<char, int>(receiver.Inspect);
        char[] buffer = new char[3];
        int flags = 0;
        try { write.BeginInvoke(buffer, x, null, null); }
        catch (PlatformNotSupportedException) { flags |= 1; }
        try { write.EndInvoke(null); }
        catch (PlatformNotSupportedException) { flags |= 2; }
        try { read.BeginInvoke(buffer, x, null, null); }
        catch (PlatformNotSupportedException) { flags |= 4; }
        try { read.EndInvoke(null); }
        catch (PlatformNotSupportedException) { flags |= 8; }
        return x ^ flags;
    }
}
