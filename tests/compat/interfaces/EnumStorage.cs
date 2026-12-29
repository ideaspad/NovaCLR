// Each call crosses two closed slots with the same receiver. All eight
// nominal types have the same literals, but distinct storage signatures.
public enum CodeI1 : sbyte { Zero = 0, One = 1 }
public enum CodeU1 : byte { Zero = 0, One = 1 }
public enum CodeI2 : short { Zero = 0, One = 1 }
public enum CodeU2 : ushort { Zero = 0, One = 1 }
public enum CodeI4 : int { Zero = 0, One = 1 }
public enum CodeU4 : uint { Zero = 0, One = 1 }
public enum CodeI8 : long { Zero = 0, One = 1 }
public enum CodeU8 : ulong { Zero = 0, One = 1 }

public interface IEnumRound<T>
{
    T Encode(int value);
    int Decode(T value);
}

public sealed class EnumRound : IEnumRound<CodeI1>, IEnumRound<CodeU1>, IEnumRound<CodeI2>,
                                IEnumRound<CodeU2>, IEnumRound<CodeI4>, IEnumRound<CodeU4>,
                                IEnumRound<CodeI8>, IEnumRound<CodeU8>
{
    CodeI1 IEnumRound<CodeI1>.Encode(int value) => (CodeI1)value;
    int IEnumRound<CodeI1>.Decode(CodeI1 value) => (int)value + 1;
    CodeU1 IEnumRound<CodeU1>.Encode(int value) => (CodeU1)value;
    int IEnumRound<CodeU1>.Decode(CodeU1 value) => (int)value + 18;
    CodeI2 IEnumRound<CodeI2>.Encode(int value) => (CodeI2)value;
    int IEnumRound<CodeI2>.Decode(CodeI2 value) => (int)value + 35;
    CodeU2 IEnumRound<CodeU2>.Encode(int value) => (CodeU2)value;
    int IEnumRound<CodeU2>.Decode(CodeU2 value) => (int)value + 52;
    CodeI4 IEnumRound<CodeI4>.Encode(int value) => (CodeI4)value;
    int IEnumRound<CodeI4>.Decode(CodeI4 value) => (int)value + 69;
    CodeU4 IEnumRound<CodeU4>.Encode(int value) => (CodeU4)value;
    int IEnumRound<CodeU4>.Decode(CodeU4 value) => (int)value + 86;
    CodeI8 IEnumRound<CodeI8>.Encode(int value) => (CodeI8)(((long)value << 32) | (uint)(value ^ 47));
    int IEnumRound<CodeI8>.Decode(CodeI8 value) => (int)((long)value >> 32) - (int)value + 103;
    CodeU8 IEnumRound<CodeU8>.Encode(int value) => (CodeU8)(((ulong)value << 32) | (uint)(value ^ 47));
    int IEnumRound<CodeU8>.Decode(CodeU8 value) => (int)((ulong)value >> 32) - (int)value + 120;
}

public static class EnumCases
{
    public static int RoundI1(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeI1>)r).Decode(((IEnumRound<CodeI1>)r).Encode(value));
    }

    public static int RoundU1(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeU1>)r).Decode(((IEnumRound<CodeU1>)r).Encode(value));
    }

    public static int RoundI2(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeI2>)r).Decode(((IEnumRound<CodeI2>)r).Encode(value));
    }

    public static int RoundU2(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeU2>)r).Decode(((IEnumRound<CodeU2>)r).Encode(value));
    }

    public static int RoundI4(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeI4>)r).Decode(((IEnumRound<CodeI4>)r).Encode(value));
    }

    public static int RoundU4(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeU4>)r).Decode(((IEnumRound<CodeU4>)r).Encode(value));
    }

    public static int RoundI8(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeI8>)r).Decode(((IEnumRound<CodeI8>)r).Encode(value));
    }

    public static int RoundU8(int value)
    {
        var r = new EnumRound();
        return ((IEnumRound<CodeU8>)r).Decode(((IEnumRound<CodeU8>)r).Encode(value));
    }
}
