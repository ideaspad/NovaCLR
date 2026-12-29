using System;

internal enum ArraySByte : sbyte { Low = -128, High = 127 }
internal enum ArrayByte : byte { High = 255 }
internal enum ArrayOtherByte : byte { High = 255 }
internal enum ArrayShort : short { Low = -32768, High = 32767 }
internal enum ArrayUShort : ushort { High = 65535 }

public static class NarrowEnumArrayCases
{
    private static ArraySByte Next(ArraySByte value) => unchecked((ArraySByte)((int)value + 1));

    public static int SignedByte(int x)
    {
        var data = new ArraySByte[3];
        data[1] = unchecked((ArraySByte)(x + 127));
        data[2] = Next(data[1]);
        return (int)data[0] + (int)data[1] * 257 + (int)data[2];
    }

    public static int UnsignedByte(int x)
    {
        var data = new ArrayByte[2];
        data[0] = unchecked((ArrayByte)(x - 1));
        data[1] = unchecked((ArrayByte)(x + 128));
        return (int)data[0] * 257 + (int)data[1];
    }

    public static int SignedShort(int x)
    {
        var data = new ArrayShort[2];
        data[0] = unchecked((ArrayShort)(x + 32768));
        data[1] = ArrayShort.High;
        return (int)data[0] * 19 + (int)data[1];
    }

    public static int UnsignedShort(int x)
    {
        var data = new ArrayUShort[2];
        data[0] = unchecked((ArrayUShort)(x + 32768));
        data[1] = ArrayUShort.High;
        return (int)data[0] * 19 + (int)data[1];
    }

    private static int Select(ArrayByte[] data) => 17 + (int)data[0];
    private static int Select(ArrayOtherByte[] data) => 33 - (int)data[0];

    public static int SameWidth(int x)
    {
        var first = new ArrayByte[1];
        var second = new ArrayOtherByte[1];
        first[0] = unchecked((ArrayByte)x);
        second[0] = unchecked((ArrayOtherByte)x);
        return Select(first) * 11 + Select(second);
    }

    private static ArrayShort[] Put(ArrayShort[] values, ArrayShort value)
    {
        values[0] = value;
        return values;
    }

    public static int PassAndReturn(int x)
    {
        var values = new ArrayShort[3];
        var alias = Put(values, unchecked((ArrayShort)x));
        alias[1] = ArrayShort.Low;
        return (int)values[0] + alias.Length + (int)values[1];
    }

    public static int Bounds(int x)
    {
        var data = new ArrayUShort[1];
        data[0] = ArrayUShort.High;
        try
        {
            data[x] = (ArrayUShort)3;
            return (int)data[0];
        }
        catch (IndexOutOfRangeException)
        {
            return -(int)data[0];
        }
    }

    public static int NullAndEmpty(int x)
    {
        ArraySByte[] data = x < 0 ? null : new ArraySByte[0];
        try
        {
            return (int)data[0];
        }
        catch (NullReferenceException)
        {
            return 73;
        }
        catch (IndexOutOfRangeException)
        {
            return 97;
        }
    }

    private static ArrayByte[] Choose(ArrayByte[] first, ArrayByte[] second, int x) =>
        x < 0 ? first : second;

    public static int AliasAndCopy(int x)
    {
        var first = new ArrayByte[2];
        var second = new ArrayByte[2];
        first[1] = unchecked((ArrayByte)(x + 128));
        second[1] = first[1];
        var alias = Choose(first, second, x);
        alias[1] = ArrayByte.High;
        return (first == alias ? 19 : 29) + (int)first[1] * 257 + (int)second[1];
    }

    public static int PlainControl(int x)
    {
        var first = new sbyte[1];
        var second = new ushort[1];
        first[0] = unchecked((sbyte)(x + 128));
        second[0] = unchecked((ushort)(x + 32768));
        return first[0] * 257 + second[0];
    }
}
