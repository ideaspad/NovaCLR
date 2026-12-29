extern alias mirror;

using System;
using LongFirst = System.Collections.Generic.KeyValuePair<long, int>;
using LongLast = System.Collections.Generic.KeyValuePair<int, long>;
using LongPair = System.Collections.Generic.KeyValuePair<long, long>;
using Pair = System.Collections.Generic.KeyValuePair<int, int>;
using System.Globalization;
using System.IO;
using System.Security;
using Twin = mirror::Linked.Narrow;
using OtherChoice = mirror::Linked.Choice<mirror::Linked.Narrow>;

namespace Linked;

public static class Bridge
{
    // The two generic calls share every numeric token in their respective
    // definitions. Opposite branches make a swapped callee observable.
    public static int Across(int x)
    {
        int first = (int)Choice<Narrow>.Take<Narrow>((Narrow)x, (Narrow)3, (Narrow)(x + 11), x);
        int second = (int)OtherChoice.Take<Twin>((Twin)(first + 19), (Twin)7, (Twin)(first - 23), x);
        return (first << 8) | second;
    }

    public static int Foreign(int x) =>
        (int)Choice<Narrow>.Take<Twin>((Narrow)x, (Twin)3, (Narrow)(x + 11), x);

    public static int ReturnPath(int x)
    {
        int first = (int)Choice<Narrow>.Return<Twin>((Narrow)x, (Twin)(x - 17), (Twin)(x + 23), x);
        int second = (int)Choice<Twin>.Choose<Narrow>((Twin)first, (Twin)(x + 7), (Narrow)x, x);
        int third = (int)Choice<Narrow>.Return<Narrow>((Narrow)second, (Narrow)(first + 3), (Narrow)x, -x);
        int fourth = (int)Choice<Narrow>.Choose<Narrow>((Narrow)third, (Narrow)(x - 2), (Narrow)first, x);
        return (fourth << 24) | (first << 16) | (second << 8) | third;
    }

    public static int ForwardSame(int x)
    {
        int a = (int)Route<Narrow>.Same((Narrow)(x + 23), (Narrow)(x - 7), x);
        int b = (int)Route<Twin>.Same((Twin)(x - 31), (Twin)(a + 19), x);
        return (a << 8) | b;
    }

    public static int ForwardMixed(int x)
    {
        int a = (int)Route<Narrow>.Forward<Twin>((Narrow)x, (Twin)(x + 11), (Twin)(x - 3), x);
        int b = (int)Route<Twin>.Forward<Narrow>((Twin)a, (Narrow)(a + 31), (Narrow)(x - 19), x);
        return (a << 8) | b;
    }

    public static int ForwardAlias(int x) =>
        (int)Route<Twin>.Forward<Twin>((Twin)x, (Twin)(x + 3), (Twin)(x - 5), x);

    public static int Inherited(int x)
    {
        int first = (int)Lookup<Narrow, Packet<Packet<Twin>>>.Pick<Narrow>(
            (Narrow)(x + 9), (Narrow)(x - 13), (Narrow)x, x);
        int second = (int)Lookup<Twin, Packet<Packet<Narrow>>>.Pick<Twin>(
            (Twin)(first + 19), (Twin)(x - 23), (Twin)x, x + 7);
        return (first << 8) | second;
    }

    public static int Different(int x) =>
        (int)Lookup<Narrow, Packet<Packet<Twin>>>.Pick<Twin>((Narrow)x, (Narrow)(x + 5), (Twin)x, x);

    public static int Dropped(int x) =>
        (int)Lookup<Narrow, string>.Pick<Narrow>((Narrow)x, (Narrow)(x - 29), (Narrow)x, x);

    public static int PairValue(int x)
    {
        var a = new Pair(x * 3, x + 5);
        var b = new Pair(7 - x, x * 19);
        var result = Holder<Pair>.Select(a, b, x);
        var rotated = Holder<int>.Rotate<Pair>(result, a, x);
        return (result.Key * 31) ^ result.Value ^ rotated.Key ^ (rotated.Value * 13);
    }

    public static int WrongPair(int x) =>
        Holder<System.Collections.Generic.KeyValuePair<int, uint>>.Tag(x);

    public static int WrongImage(int x) =>
        Holder<mirror::System.Collections.Generic.KeyValuePair<int, int>>.Tag(x);

    public static int RoundTrip(int x)
    {
        var a = new Pair(x + 7, x * 29);
        var b = new Pair(x * 11, x - 23);
        var first = Shift<Pair>.Move<int>(a, b, x, x);
        var second = Shift<Pair>.Mirror<int>(a, b, x, x);
        var third = Shift<int>.Back<Pair>(first, second, x, x);
        return first.Key ^ (second.Value * 11) ^ (third.Key * 23) ^ (third.Value * 17);
    }

    public static int MixedPair(int x)
    {
        var a = new Pair(x * 17, x - 43);
        var b = new Pair(x + 5, x * 31);
        var first = Shift<Pair>.Move<Narrow>(a, b, (Narrow)x, x);
        var second = Shift<Pair>.Move<Twin>(b, a, (Twin)x, x + 1);
        return (first.Key * 11) ^ first.Value ^ second.Key ^ (second.Value * 13);
    }

    public static int PairAlias(int x)
    {
        var a = new Pair(x, x * 19);
        var b = new Pair(41 - x, x + 13);
        var value = Shift<Pair>.Move<Pair>(a, b, a, x);
        return value.Key ^ (value.Value * 17);
    }

    public static int PairSame(int x)
    {
        var a = new Pair(x, x * 19);
        var b = new Pair(41 - x, x + 13);
        var value = Shift<Pair>.Same(a, b, x);
        return value.Key ^ (value.Value * 17);
    }

    public static int WrittenPair(int x)
    {
        var a = new Pair(x * 17, x + 39);
        var b = new Pair(x - 81, x * 29);
        var first = RecordPipe<int, short>.Route<byte, int>(a, b, (short)x, (byte)x, x);
        var second = RecordPipe<int, short>.Route<byte, int>(b, first, (short)x, (byte)x, x + 3);
        var third = RecordPipe<byte, long>.Fixed(second, a, x);
        return first.Key ^ (first.Value * 13) ^ (second.Key * 3) ^ second.Value ^ (third.Key * 31) ^ third.Value;
    }

    // Only the internal graph probes bind these legal CLR calls. The two
    // element types have Int32 width, but neither is System.Int32.
    static System.Collections.Generic.KeyValuePair<Identifier, int> EnumKey(
        System.Collections.Generic.KeyValuePair<Identifier, int> value) =>
        RecordPipe<Identifier, short>.Route<byte, int>(value, value, 0, 0, 1);

    static System.Collections.Generic.KeyValuePair<int, uint> UnsignedValue(
        System.Collections.Generic.KeyValuePair<int, uint> value) =>
        RecordPipe<int, short>.Route<byte, uint>(value, value, 0, 0, 1);


    // Use both words of each Int64. Its upper word is deliberately
    // independent of the sign and value of the lower word.
    public static int LongKey(int x)
    {
        var a = new LongFirst(((long)(x ^ 0x5a381027) << 32) | (uint)(x + 17), x * 13);
        var b = new LongFirst(((long)(23 - x) << 32) | (uint)(x * 11), 73 - x);
        var pair = Shift<LongFirst>.Same(a, b, x);
        return (int)(pair.Key >> 32) ^ ((int)pair.Key * 37) ^ (pair.Value * 23);
    }

    public static int LongValue(int x)
    {
        var a = new LongLast(x * 29, ((long)(x + 7) << 32) | (uint)(x - 31));
        var b = new LongLast(41 - x, ((long)(x ^ 0x51aa0123) << 32) | (uint)(x * 3));
        var pair = Shift<LongLast>.Same(a, b, x);
        return (int)(pair.Value >> 32) ^ ((int)pair.Value * 19) ^ (pair.Key * 31);
    }

    public static int LongBoth(int x)
    {
        var a = new LongPair(((long)(x - 13) << 32) | (uint)x, ((long)(x * 7) << 32) | (uint)(x + 29));
        var b = new LongPair(~a.Key, ~a.Value);
        var pair = Shift<LongPair>.Same(a, b, x);
        return (int)(pair.Value >> 32) ^ ((int)pair.Value * 3) ^ ((int)(pair.Key >> 32) * 5) ^ ((int)pair.Key * 17);
    }

    public static int Ordered(int x)
    {
        var a = new LongFirst(((long)(x - 33) << 32) | (uint)x, 73 - x);
        var b = new LongLast(13 * x, ((long)(x + 19) << 32) | (uint)(5 - x));
        var other = new LongFirst(~a.Key, x);
        var left = Shift<LongFirst>.Move<LongLast>(a, other, b, x);
        var mirror = Shift<LongFirst>.Mirror<LongLast>(a, other, b, x);
        var right = Shift<LongFirst>.Back<LongLast>(b, new LongLast(-x, ~b.Value), left, x + 1);
        return (int)(left.Key >> 32) ^ left.Value ^ right.Key ^ (int)(right.Value >> 32)
            ^ ((int)(mirror.Key >> 32) * 7) ^ ((int)mirror.Key * 17) ^ (mirror.Value * 37);
    }

    public static int WrittenLong(int x)
    {
        var a = new LongFirst(((long)(x + 37) << 32) | (uint)(x * 5), 41 - x);
        var b = new LongLast(x + 9, ((long)(x * 13) << 32) | (uint)(23 - x));
        var key = RecordPipe<long, short>.Route<byte, int>(a, new LongFirst(~a.Key, x), (short)x, (byte)x, x);
        var value = RecordPipe<int, short>.Route<byte, long>(b, new LongLast(-x, ~b.Value), (short)x, (byte)x, x + 1);
        var pair = RecordPipe<long, short>.Route<byte, long>(
            new LongPair(key.Key, value.Value), new LongPair(value.Value, key.Key), (short)x, (byte)x, x + 3);
        return (int)(pair.Key >> 32) ^ ((int)pair.Key * 3) ^ ((int)(pair.Value >> 32) * 19)
            ^ ((int)pair.Value * 23) ^ key.Value ^ value.Key;
    }

    static System.Collections.Generic.KeyValuePair<long, ulong> UnsignedLong(
        System.Collections.Generic.KeyValuePair<long, ulong> x) =>
        RecordPipe<long, short>.Route<byte, ulong>(x, x, 0, 0, 1);

    static System.Collections.Generic.KeyValuePair<SequenceId, int> NamedLong(
        System.Collections.Generic.KeyValuePair<SequenceId, int> x) =>
        RecordPipe<SequenceId, short>.Route<byte, int>(x, x, 0, 0, 1);

    static void WidePairs()
    {
        Console.WriteLine($"{Environment.Version} width={IntPtr.Size}");
        Console.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
        static void Row(Func<int, int> call, int[] values) =>
            Console.WriteLine($"{call.Method.Name} {string.Join(" ", Array.ConvertAll(values, x => call(x)))}");
        Row(LongKey, inputs);
        Row(LongValue, inputs);
        Row(LongBoth, inputs);
        try { Row(Ordered, inputs); }
        catch (VerificationException) { Console.WriteLine("Ordered VerificationException"); }
        Row(WrittenLong, inputs);
        if (UnsignedLong(new(-1, ulong.MaxValue)).Value != ulong.MaxValue ||
            NamedLong(new(SequenceId.Start, 7)).Key != SequenceId.Start)
            throw new InvalidDataException("unexpected Int64-width controls");
    }

    static void Hierarchy()
    {
        int[] inputs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
        static void Row(Func<int, int> call, int[] values) =>
            Console.WriteLine($"{call.Method.Name} {string.Join(" ", Array.ConvertAll(values, x => call(x)))}");
        Row(PairSame, inputs);
        try { Row(RoundTrip, inputs); }
        catch (VerificationException) { Console.WriteLine("RoundTrip VerificationException"); }
        try { Row(MixedPair, inputs); }
        catch (VerificationException) { Console.WriteLine("MixedPair VerificationException"); }
        try { Row(PairAlias, inputs); }
        catch (VerificationException) { Console.WriteLine("PairAlias VerificationException"); }
        Row(PairSame, inputs);
        try { Row(PairValue, inputs); }
        catch (TypeLoadException) { Console.WriteLine("PairValue TypeLoadException"); }
        try { Row(WrongPair, inputs); }
        catch (TypeLoadException) { Console.WriteLine("WrongPair TypeLoadException"); }
        try { Row(WrongImage, inputs); }
        catch (TypeLoadException) { Console.WriteLine("WrongImage TypeLoadException"); }
        Row(Inherited, inputs);
        try { Row(Different, inputs); }
        catch (VerificationException) { Console.WriteLine("Different VerificationException"); }
        try { Row(Dropped, inputs); }
        catch (TypeLoadException) { Console.WriteLine("Dropped TypeLoadException"); }
        Row(Inherited, inputs);
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (args is ["wide-pairs"])
        {
            WidePairs();
            return;
        }
        if (args is ["records"])
        {
            Console.WriteLine($"{Environment.Version} width={IntPtr.Size}");
            Console.WriteLine(typeof(object).Assembly.Location);
            var key = new System.Collections.Generic.KeyValuePair<Identifier, int>(Identifier.One, 7);
            var unsigned = new System.Collections.Generic.KeyValuePair<int, uint>(-1, uint.MaxValue);
            if (EnumKey(key).Key != key.Key || UnsignedValue(unsigned).Value != unsigned.Value)
                throw new InvalidDataException("unexpected equal-width pair controls");
            int[] recordInputs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
            Console.WriteLine($"WrittenPair {string.Join(" ", Array.ConvertAll(recordInputs, WrittenPair))}");
            return;
        }
        if (args is ["hierarchy"])
        {
            Console.WriteLine($"{Environment.Version} width={IntPtr.Size}");
            Hierarchy();
            return;
        }
        var left = typeof(Narrow);
        var right = typeof(Twin);
        if (left.Assembly == right.Assembly || left.FullName != right.FullName ||
            left.MetadataToken != right.MetadataToken || Enum.GetUnderlyingType(left) != typeof(byte) ||
            Enum.GetUnderlyingType(right) != typeof(byte) ||
            typeof(Choice<Narrow>).GetMethod("Take").MetadataToken != typeof(OtherChoice).GetMethod("Take").MetadataToken)
            throw new InvalidDataException("expected colliding enum and method tokens in distinct assemblies");
        Console.WriteLine($"{Environment.Version} width={IntPtr.Size}");
        Console.WriteLine($"{left.Assembly.GetName().Name} {right.Assembly.GetName().Name} {left.MetadataToken:X8}");
        int[] values = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
        Console.WriteLine($"Across {string.Join(" ", Array.ConvertAll(values, Across))}");
        var methodLocal = typeof(Choice<>).GetMethod("Return").GetMethodBody().LocalVariables;
        var typeLocal = typeof(Choice<>).GetMethod("Choose").GetMethodBody().LocalVariables;
        if (methodLocal.Count != 1 || !methodLocal[0].LocalType.IsGenericMethodParameter ||
            typeLocal.Count != 1 || !typeLocal[0].LocalType.IsGenericTypeParameter)
            throw new InvalidDataException("expected one method local and one owner local");
        Console.WriteLine($"ReturnPath {string.Join(" ", Array.ConvertAll(values, ReturnPath))}");
        try { Console.WriteLine($"Foreign {string.Join(" ", Array.ConvertAll(values, Foreign))}"); }
        catch (VerificationException) { Console.WriteLine("Foreign VerificationException"); }
        Console.WriteLine($"ForwardSame {string.Join(" ", Array.ConvertAll(values, ForwardSame))}");
        try { Console.WriteLine($"ForwardMixed {string.Join(" ", Array.ConvertAll(values, ForwardMixed))}"); }
        catch (VerificationException) { Console.WriteLine("ForwardMixed VerificationException"); }
        try { Console.WriteLine($"ForwardAlias {string.Join(" ", Array.ConvertAll(values, ForwardAlias))}"); }
        catch (VerificationException) { Console.WriteLine("ForwardAlias VerificationException"); }
        Console.WriteLine($"Across {string.Join(" ", Array.ConvertAll(values, Across))}");
    }
}

public enum SequenceId : long { Start = -3 }
