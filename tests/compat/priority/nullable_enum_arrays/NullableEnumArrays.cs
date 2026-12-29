using System;

internal enum Mode { Zero, Ready, Failed = -5, Edge = int.MinValue }
internal enum State { Zero, Ready, Failed = -5, Edge = int.MinValue }
internal enum SignedByte : sbyte { Zero, Low = -128, High = 127 }
internal enum UnsignedByte : byte { Zero, High = 255 }
internal enum SignedShort : short { Zero, Low = -32768, High = 32767 }
internal enum UnsignedShort : ushort { Zero, High = 65535 }
internal enum UnsignedWord : uint { Zero, High = uint.MaxValue }
internal enum SignedLong : long { Zero, Low = long.MinValue, High = long.MaxValue }
internal enum UnsignedLong : ulong { Zero, High = ulong.MaxValue }

internal sealed class ModeWorker
{
    private readonly int salt;

    internal ModeWorker(int x)
    {
        salt = x;
    }

    internal Mode?[] Store(Mode?[] values, Mode? item)
    {
        values[1] = item;
        GC.Collect();
        values[2] = (Mode)~salt;
        return values;
    }

    internal Mode? Fetch(Mode?[] values, int index)
    {
        GC.Collect();
        return values[index];
    }

    internal Mode? Relay(Mode? value) => value;
}

public static class NullableEnumArrays
{
    private static int ReadMode(Mode?[] values, int index) =>
        (int)values[index].GetValueOrDefault(Mode.Failed);

    private static int ReadState(State?[] values, int index) =>
        (int)values[index].GetValueOrDefault(State.Failed);

    private static int ReadInteger(int?[] values, int index) =>
        values[index].GetValueOrDefault(-5);

    private static int UnwrapMode(Mode? value) => (int)value.GetValueOrDefault(Mode.Ready);
    private static int UnwrapState(State? value) => (int)value.GetValueOrDefault(State.Ready);

    public static int IntegerControl(int x)
    {
        int?[] values = new int?[2];
        values[1] = x;
        return ReadInteger(values, 1);
    }

    public static int Defaults(int x)
    {
        Mode?[] values = new Mode?[2];
        if (values[0].HasValue || values[0].GetValueOrDefault() != Mode.Zero) return 11;
        return (int)values[1].GetValueOrDefault((Mode)x);
    }

    public static int Store(int x)
    {
        Mode?[] values = new Mode?[2];
        values[1] = (Mode)x;
        return ReadMode(values, 1);
    }

    public static int SameWidth(int x)
    {
        State?[] values = new State?[2];
        values[1] = (State)x;
        return ReadState(values, 1);
    }

    public static int Transfer(int x)
    {
        Mode?[] values = new Mode?[3];
        var worker = new ModeWorker(x);
        Mode?[] alias = worker.Store(values, (Mode)x);
        Mode? saved = worker.Relay(worker.Fetch(alias, 1));
        GC.Collect();
        alias[1] = null;
        if (values[1].HasValue || values[2].Value != (Mode)~x) return 17;
        return UnwrapMode(saved);
    }

    public static int Copy(int x)
    {
        State?[] values = new State?[3];
        values[0] = (State)x;
        values[1] = values[0];
        values[0] = null;
        if (values[0].HasValue || values[2].HasValue) return 19;
        return UnwrapState(values[1]);
    }

    public static int Clear(int x)
    {
        Mode?[] values = new Mode?[2];
        values[0] = Mode.Zero;
        if (!values[0].HasValue || values[0].Value != Mode.Zero) return 23;
        values[0] = null;
        return (int)values[0].GetValueOrDefault((Mode)x);
    }

    public static int Missing(int x)
    {
        var worker = new ModeWorker(x);
        Mode?[] values = new Mode?[3];
        try { return (int)values[0].Value; }
        catch (InvalidOperationException)
        {
            worker.Store(values, (Mode)x);
            return (int)worker.Fetch(values, 1).Value;
        }
    }

    public static int Bounds(int x)
    {
        Mode?[] values = new Mode?[1];
        try { return ReadMode(values, x < 0 ? -1 : 1); }
        catch (IndexOutOfRangeException)
        {
            values[0] = (Mode)~x;
            return ReadMode(values, 0);
        }
    }

    public static int NullArray(int x)
    {
        try { return ReadState(null, 0); }
        catch (NullReferenceException)
        {
            State?[] values = new State?[1];
            values[0] = (State)x;
            return ReadState(values, 0);
        }
    }

    private static long Pack(int x) => unchecked(((long)x << 32) | (uint)~x);

    private static SignedLong?[] WideStore(SignedLong?[] values, SignedLong? item)
    {
        values[1] = item;
        GC.Collect();
        return values;
    }

    public static int Wide(int x)
    {
        SignedLong?[] values = new SignedLong?[2];
        SignedLong?[] alias = WideStore(values, (SignedLong)Pack(x));
        if (alias[0].GetValueOrDefault(SignedLong.Low) != SignedLong.Low) return 29;
        if ((long)values[1].Value != Pack(x)) return 31;
        return (int)((long)alias[1].GetValueOrDefault() >> 32);
    }

    public static int Unsigned(int x)
    {
        UnsignedLong?[] values = new UnsignedLong?[2];
        values[1] = (UnsignedLong)unchecked((ulong)Pack(x));
        if (values[0].GetValueOrDefault(UnsignedLong.High) != UnsignedLong.High) return 37;
        if ((ulong)values[1].GetValueOrDefault() != unchecked((ulong)Pack(x))) return 41;
        return (int)((ulong)values[1].Value >> 32);
    }

    public static int SignedByteSlot(int x)
    {
        SignedByte?[] values = new SignedByte?[2];
        values[1] = (SignedByte)unchecked((sbyte)x);
        if (values[0].GetValueOrDefault(SignedByte.High) != SignedByte.High) return 43;
        return unchecked((int)values[1].GetValueOrDefault());
    }

    public static int UnsignedByteSlot(int x)
    {
        UnsignedByte?[] values = new UnsignedByte?[2];
        values[1] = (UnsignedByte)unchecked((byte)x);
        if (values[0].GetValueOrDefault(UnsignedByte.High) != UnsignedByte.High) return 43;
        return unchecked((int)values[1].GetValueOrDefault());
    }

    public static int SignedShortSlot(int x)
    {
        SignedShort?[] values = new SignedShort?[2];
        values[1] = (SignedShort)unchecked((short)x);
        if (values[0].GetValueOrDefault(SignedShort.High) != SignedShort.High) return 43;
        return unchecked((int)values[1].GetValueOrDefault());
    }

    public static int UnsignedShortSlot(int x)
    {
        UnsignedShort?[] values = new UnsignedShort?[2];
        values[1] = (UnsignedShort)unchecked((ushort)x);
        if (values[0].GetValueOrDefault(UnsignedShort.High) != UnsignedShort.High) return 43;
        return unchecked((int)values[1].GetValueOrDefault());
    }

    public static int UnsignedWordSlot(int x)
    {
        UnsignedWord?[] values = new UnsignedWord?[2];
        values[1] = (UnsignedWord)unchecked((uint)x);
        if (values[0].GetValueOrDefault(UnsignedWord.High) != UnsignedWord.High) return 43;
        return unchecked((int)values[1].GetValueOrDefault());
    }
}
