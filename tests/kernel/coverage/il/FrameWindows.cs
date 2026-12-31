using System;

namespace MemoryProbes;

public static class FrameWindows
{
    public static int Letters(int input)
    {
        Span<char> text = stackalloc char[13];
        GC.Collect();
        return input + text.Length;
    }

    public static int Bytes(int input)
    {
        Span<byte> data = stackalloc byte[11];
        return data.Length + Letters(input);
    }

    public static int Twice(int input) => Letters(input) + Letters(input);

    private static int Fail(int input)
    {
        Span<char> data = stackalloc char[13];
        // Consume the actual length before exceptional return.
        _ = data.Length + input;
        throw null;
    }

    public static int Recover(int input)
    {
        try { return Fail(input); }
        catch (NullReferenceException) { return Letters(input); }
    }

    public static int Variable(int input)
    {
        Span<byte> bytes = stackalloc byte[input];
        return bytes.Length;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int MetadataOnly(int input)
    {
        Span<byte> data = stackalloc byte[9];
        return data.Length + input;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int Branched(int input)
    {
        if (input < 0)
        {
            GC.Collect();
            return 1;
        }
        Span<char> text = stackalloc char[6];
        if (input < 4) return 2 * text.Length;
        GC.Collect();
        return text.IsEmpty ? 3 : input + text.Length;
    }

    public static int Either(int input)
    {
        Span<byte> data = stackalloc byte[15];
        if (input == 7) return data.IsEmpty ? 1 : data.Length;
        return input + data.Length;
    }

    // A write must cover the very same element on all incoming paths.
    // A transfer must prove both input reads and writes on normal exits.
    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int Content(int input)
    {
        Span<byte> data = stackalloc byte[9];
        data[0] = (byte)input;
        return data.Length + data[0];
    }

    public static int AlternateUser(int input)
    {
        Span<byte> data = stackalloc byte[9];
        if (input == 7) return data.Length;
        return Read(data);
    }

    private static int Read(Span<byte> data) => data[0];

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int Character(int input)
    {
        Span<char> data = stackalloc char[13];
        data[7] = (char)input;
        GC.Collect();
        return data[7] + data.Length;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int BothWays(int input)
    {
        Span<byte> data = stackalloc byte[16];
        if (input == 7) data[15] = 25;
        else data[15] = 10;
        return data[15];
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int OneWay(int input)
    {
        Span<byte> data = stackalloc byte[16];
        if (input == 7) data[15] = 25;
        return data[15];
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int Separate(int input)
    {
        Span<byte> data = stackalloc byte[9];
        data[1] = (byte)input;
        data[7] = 42;
        return data[1] + data[7];
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int OtherIndex(int input)
    {
        Span<char> data = stackalloc char[9];
        if (input == 7) data[6] = 'a';
        else data[4] = 'b';
        return data[6];
    }

    public static int InitialValue(int input)
    {
        Span<byte> data = stackalloc byte[9];
        return input + data[4];
    }

    private static void Pair(int n, Span<byte> target)
    {
        target[2] = (byte)n;
        if (n < 4) target[5] = 10;
        else target[5] = 40;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int ViaCall(int input)
    {
        Span<byte> data = stackalloc byte[12];
        Pair(input, data);
        GC.Collect();
        return data[2] + data[5];
    }

    private static int Replace(Span<byte> target)
    {
        int old = target[0];
        target[0] = 9;
        return old;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int ReadThenWrite(int input)
    {
        Span<byte> data = stackalloc byte[12];
        data[0] = (byte)input;
        int old = Replace(data);
        return old + data[0];
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int MissingPrior(int input)
    {
        Span<byte> data = stackalloc byte[12];
        data[1] = (byte)input;
        return Replace(data);
    }

    private static void Partial(int n, Span<byte> data)
    {
        if (n < 4) return;
        data[4] = 58;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int NotEveryExit(int input)
    {
        Span<byte> data = stackalloc byte[12];
        Partial(input, data);
        return data[4];
    }

    private static void OrThrow(int n, Span<char> target)
    {
        if (n < 4) throw null;
        target[3] = (char)n;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    private static int Transfer(int input)
    {
        Span<char> data = stackalloc char[8];
        OrThrow(input, data);
        return data[3];
    }

    public static int NormalOnly(int input)
    {
        try { return Transfer(input); }
        catch (NullReferenceException) { return 41; }
    }

    private static void Relay(int n, Span<byte> target) => Pair(n, target);

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int UnknownRelay(int input)
    {
        Span<byte> data = stackalloc byte[12];
        Relay(input, data);
        return data[2];
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int JoinCall(int input)
    {
        Span<byte> data = stackalloc byte[12];
        if (input > 3) Pair(input, data);
        else data[2] = 31;
        return data[2];
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int MissedCall(int input)
    {
        Span<byte> data = stackalloc byte[12];
        if (input > 3) Pair(input, data);
        else data[2] = 31;
        return data[5];
    }

    private static void Reset(int n, Span<byte> target)
    {
        if (n < 0) target = default;
        target[0] = 44;
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int Reassigned(int input)
    {
        Span<byte> data = stackalloc byte[12];
        Reset(input, data);
        return data[0];
    }

    public static int Main() =>
        JoinCall(7) == 7 && JoinCall(1) == 31 && MissedCall(7) == 40 && Reassigned(7) == 44 &&
        ViaCall(7) == 47 && ViaCall(2) == 12 &&
        ReadThenWrite(7) == 16 && ReadThenWrite(265) == 18 &&
        NotEveryExit(7) == 58 && UnknownRelay(7) == 7 &&
        NormalOnly(7) == 7 && NormalOnly(-1) == 41 &&
        Letters(7) == 20 && Bytes(7) == 31 && Twice(7) == 40 &&
        Recover(7) == 20 && Variable(7) == 7 &&
        MetadataOnly(7) == 16 && Branched(-1) == 1 && Branched(2) == 12 && Branched(7) == 13 &&
        Either(7) == 15 && Either(0) == 15 && Content(7) == 16 &&
        AlternateUser(7) == 9 && AlternateUser(0) == 0 &&
        Character(7) == 20 && Character(0x10042) == 79 &&
        BothWays(7) == 25 && BothWays(0) == 10 && OneWay(7) == 25 &&
        Separate(7) == 49 && Separate(258) == 44 &&
        OtherIndex(7) == 'a' && InitialValue(7) == 7 ? 0 : 1;
}
