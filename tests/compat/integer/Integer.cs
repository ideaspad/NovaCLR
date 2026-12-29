public static class IntegerCases
{
    public static int Dispatch(int x)
    {
        switch (x)
        {
            case 0: return -31;
            case 1:
            case 6: return 11;
            case 2: return 98;
            case 3: return -7;
            case 4: return 81;
            case 5: return -120;
            case 7: return 42;
            default: return 1234;
        }
    }

    public static int Add(int x, int y) => checked(x + y);
    public static int Sub(int x, int y) => checked(x - y);
    public static int Mul(int x, int y) => checked(x * y);
    public static int AddUn(int x, int y) =>
        unchecked((int)checked(unchecked((uint)x) + unchecked((uint)y)));
    public static int SubUn(int x, int y) =>
        unchecked((int)checked(unchecked((uint)x) - unchecked((uint)y)));
    public static int MulUn(int x, int y) =>
        unchecked((int)checked(unchecked((uint)x) * unchecked((uint)y)));
    public static int AddShort(int x, int y) => checked((short)(x + y));

    public static int I1(int x) => unchecked((sbyte)x);
    public static int U1(int x) => unchecked((byte)x);
    public static int I2(int x) => unchecked((short)x);
    public static int U2(int x) => unchecked((ushort)x);

    public static int CheckedI1(int x) => checked((sbyte)x);
    public static int CheckedU1(int x) => checked((byte)x);
    public static int CheckedI2(int x) => checked((short)x);
    public static int CheckedU2(int x) => checked((ushort)x);
    public static int CheckedU4(int x) => unchecked((int)checked((uint)x));

    public static int CheckedI1Un(int x) => checked((sbyte)unchecked((uint)x));
    public static int CheckedU1Un(int x) => checked((byte)unchecked((uint)x));
    public static int CheckedI2Un(int x) => checked((short)unchecked((uint)x));
    public static int CheckedU2Un(int x) => checked((ushort)unchecked((uint)x));
    public static int CheckedI4Un(int x) => checked((int)unchecked((uint)x));
}
