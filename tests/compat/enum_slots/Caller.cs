extern alias mirror;

using System;
using Shared;
using Other = mirror::Shared.Code;

namespace Slots;

public static class Entry
{
    public static int ReadI8(int x) =>
        (int)Choice.Pick<long>((I8)(x * 31 + 3), (I8)(~x - 5), x);

    public static int ReadU8(int x) =>
        (int)Choice.Pick<long>((U8)(x * 31 + 3), (U8)(~x - 5), x);

    public static int ReadI16(int x) =>
        (int)Choice.Pick<long>((I16)(x * 31 + 3), (I16)(~x - 5), x);

    public static int ReadU16(int x) =>
        (int)Choice.Pick<long>((U16)(x * 31 + 3), (U16)(~x - 5), x);

    public static int ReadCode(int x) =>
        (int)Choice.Pick<long>((Code)(x * 31 + 3), (Code)(~x - 5), x);

    public static int ReadU32(int x) =>
        (int)Choice.Pick<long>((U32)(x * 31 + 3), (U32)(~x - 5), x);

    public static int ReadOther(int x) =>
        (int)Choice.Pick<long>((Other)(x * 31 + 3), (Other)(~x - 5), x);

    public static int ReadPeer(int x) =>
        (int)Choice.Pick<long>((Peer)(x * 31 + 3), (Peer)(~x - 5), x);

    public static int ReadOwn(int x) =>
        (int)Choice.Pick<long>((Own)(x * 31 + 3), (Own)(~x - 5), x);

    public static int ReadI64(int x)
    {
        long n = ((long)x << 32) | (uint)(~x * 3);
        long y = (long)Choice.Pick<byte>((I64)n, (I64)~n, x);
        return (int)(y >> 32) * 19 ^ (int)y;
    }

    public static int ReadU64(int x)
    {
        ulong n = ((ulong)(uint)(~x) << 32) | (uint)(x * 7);
        ulong y = (ulong)Choice.Pick<byte>((U64)n, (U64)(n ^ 0xb185777788880011UL), x);
        return (int)(y >> 34) * 17 ^ (int)y;
    }

    public static int Direct(int x) => (int)Pair<int>.Original<byte>((Code)(3 * x - 1), x ^ 17);
    public static int Strict(int x) =>
        (int)Pair<long>.Cross<int>((Code)~x, (Other)(x * 19), (Other)(2 - x), x);

    public static int Relay(int x)
    {
        int a = (int)Hop<int>.Back<short>((Code)x, (Code)(x - 5), x);
        int b = (int)Hop<int>.Back<short>((Other)x, (Other)(x - 5), x);
        return a * 31 + b;
    }

    public static int Chain(int x) =>
        (int)Hop<int>.Switch<long>((Code)~x, (Other)(x * 7), (Other)(4 - x), x);

    public static int Foreign(int x) => (int)Hop<int>.Local((Own)(x + 3), (Own)(~x * 5), x);
    public static int OnlyLocal(int x) => Pair<long>.Local<int>(x);

    public static int Guard(int x) => Choice.Guard<int>(new Packet { Field = x });

    public static int Day(int x) => (int)Calendar<Code>.PickDay<Other>(
        (Code)x, (Other)~x, (DayOfWeek)(x - 2), (DayOfWeek)(x ^ 6), x);

    public static int Kind(int x) => (int)Calendar<Code>.PickDay<Other>(
        (Code)x, (Other)~x, (DateTimeKind)(x - 2), (DateTimeKind)(x ^ 6), x);

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Console.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
        Func<int, int>[] calls = [
            ReadCode, ReadOther, ReadPeer, ReadOwn, ReadI8, ReadU8, ReadI16, ReadU16, ReadU32, ReadI64, ReadU64,
            Direct, Strict, Relay, Chain, Foreign, OnlyLocal, Guard, Day, Kind
        ];
        foreach (var call in calls)
        {
            try
            {
                Console.WriteLine(call.Method.Name + " " + string.Join(" ", Array.ConvertAll(inputs, v => call(v))));
            }
            catch (Exception error) when (error is MissingMethodException or System.Security.VerificationException)
            {
                Console.WriteLine(call.Method.Name + " " + error.GetType().Name);
            }
        }
    }
}
