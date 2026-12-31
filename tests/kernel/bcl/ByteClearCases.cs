using System;
using System.Runtime.CompilerServices;

namespace RawClear;

public static class Cases
{
    private struct Duo<T> { public T Value; public int Stamp; }
    private static int ClearBytes(int n)
    {
        var data = new byte[n + 2];
        data[0] = 11;
        data[n + 1] = 19;
        for (int i = 1; i <= n; ++i) data[i] = 37;
        new Span<byte>(data, 1, n).Clear();
        for (int i = 1; i <= n; ++i) if (data[i] != 0) return -i;
        return data[0] + data[n + 1] + n;
    }

    public static int Bytes0() => ClearBytes(0);
    public static int Bytes1() => ClearBytes(1);
    public static int Bytes2() => ClearBytes(2);
    public static int Bytes3() => ClearBytes(3);
    public static int Bytes4() => ClearBytes(4);
    public static int Bytes5() => ClearBytes(5);
    public static int Bytes7() => ClearBytes(7);
    public static int Bytes8() => ClearBytes(8);
    public static int Bytes9() => ClearBytes(9);
    public static int Bytes15() => ClearBytes(15);
    public static int Bytes16() => ClearBytes(16);
    public static int Bytes17() => ClearBytes(17);
    public static int Bytes31() => ClearBytes(31);
    public static int Bytes32() => ClearBytes(32);
    public static int Bytes33() => ClearBytes(33);
    public static int Bytes47() => ClearBytes(47);
    public static int Bytes48() => ClearBytes(48);
    public static int Bytes49() => ClearBytes(49);
    public static int Bytes63() => ClearBytes(63);
    public static int Bytes64() => ClearBytes(64);
    public static int Bytes65() => ClearBytes(65);
    public static int Bytes127() => ClearBytes(127);
    public static int Bytes128() => ClearBytes(128);
    public static int Bytes129() => ClearBytes(129);
    public static int Bytes255() => ClearBytes(255);
    public static int Bytes256() => ClearBytes(256);
    public static int Bytes257() => ClearBytes(257);
    public static int Bytes319() => ClearBytes(319);
    public static int Bytes509() => ClearBytes(509);
    public static int Bytes512() => ClearBytes(512);
    public static int Bytes1023() => ClearBytes(1023);
    public static int Bytes1024() => ClearBytes(1024);
    public static int Bytes1025() => ClearBytes(1025);
    public static int Bytes2049() => ClearBytes(2049);

    public static int Default()
    {
        default(Span<long>).Clear();
        return 57;
    }

    public static int Struct()
    {
        var data = new Duo<int>[7];
        data[0].Value = 29;
        data[6].Stamp = 73;
        data[1].Value = 37;
        data[5].Stamp = 83;
        new Span<Duo<int>>(data, 1, 5).Clear();
        GC.Collect();
        return data[0].Value + data[6].Stamp + data[1].Value + data[5].Stamp;
    }

    public static int Wide()
    {
        var data = new long[132];
        data[0] = 29;
        data[131] = 73;
        data[1] = -1;
        data[130] = -1;
        new Span<long>(data, 1, 130).Clear();
        return (int)(data[0] + data[1] + data[130] + data[131]);
    }

    public static int OnlyLarge()
    {
        var data = new byte[1025];
        new Span<byte>(data).Clear();
        return data[1024];
    }

    public static int Read()
    {
        int x = 19;
        return Unsafe.As<int, byte>(ref x);
    }
    public static int Overwrite()
    {
        int x = 17;
        Unsafe.As<int, byte>(ref x) = 192;
        return x;
    }
    public static int HideReference()
    {
        object obj = null;
        Unsafe.As<object, byte>(ref obj) = 0;
        return obj == null ? 0 : 1;
    }
    public static int UnrelatedStore()
    {
        byte x = 8;
        Unsafe.WriteUnaligned(ref x, 71);
        return x;
    }
}
