using System.Text.RegularExpressions;

// All three results project to I4. The declaring argument is part of the
// interface identity even when the calling convention and stack agree.
public interface IRawResult<T> { T Read(uint value); }
public interface IRawInput<T> { int Read(T value); }

// Keep the external enum in the method signature. The local constraint
// checker has no dependency closure for external generic arguments.
public interface IEnumResult<T> { RegexOptions Read(T value); }
public interface IEnumInput<T> { T Read(RegexOptions value); }

public sealed class RawReceiver : IRawResult<int>, IRawResult<bool>, IEnumResult<uint>,
                                  IRawInput<int>, IEnumInput<int>, IRawInput<bool>
{
    int IRawResult<int>.Read(uint value) => (int)value + 911;
    bool IRawResult<bool>.Read(uint value) => value > 42;
    RegexOptions IEnumResult<uint>.Read(uint value) => (RegexOptions)(value ^ 73);
    int IRawInput<int>.Read(int value) => value - 37;
    int IEnumInput<int>.Read(RegexOptions value) => 3 * (int)value;
    int IRawInput<bool>.Read(bool value) => value ? 227 : 199;
}

// The simple names, literal values and underlying storage agree. A
// MemberRef must retain its exact generic argument through dispatch.
public static class East { public enum Mode : int { Zero = 0, One = 1 } }
public static class West { public enum Mode : int { Zero = 0, One = 1 } }

public interface IEnumSlot<T> { int Read(T value); }

public sealed class EnumReceiver : IEnumSlot<East.Mode>, IEnumSlot<West.Mode>, IEnumSlot<int>
{
    int IEnumSlot<East.Mode>.Read(East.Mode x) => 5 * (int)x + 31;
    int IEnumSlot<West.Mode>.Read(West.Mode x) => 7 * (int)x - 43;
    int IEnumSlot<int>.Read(int x) => x ^ 181;
    public int Read(East.Mode x) => (int)x - 11;
    public int Read(West.Mode x) => (int)x + 29;
}

public static class RawSlotCases
{
    public static int ResultInt(int x) => ((IRawResult<int>)new RawReceiver()).Read((uint)x);
    public static int ResultFlag(int x) => ((IRawResult<bool>)new RawReceiver()).Read((uint)x) ? 101 : 137;
    public static int ResultEnum(int x) => (int)((IEnumResult<uint>)new RawReceiver()).Read((uint)x);
    public static int InputInt(int x) => ((IRawInput<int>)new RawReceiver()).Read(x);
    public static int InputEnum(int x) => ((IEnumInput<int>)new RawReceiver()).Read((RegexOptions)x);
    public static int InputFlag(int x) => ((IRawInput<bool>)new RawReceiver()).Read(x != 0);

    public static int LocalEast(int x) => ((IEnumSlot<East.Mode>)new EnumReceiver()).Read((East.Mode)x);
    public static int LocalWest(int x) => ((IEnumSlot<West.Mode>)new EnumReceiver()).Read((West.Mode)x);
    public static int LocalInt(int x) => ((IEnumSlot<int>)new EnumReceiver()).Read(x);

    public static int SwitchEnums(int x)
    {
        var value = new EnumReceiver();
        int east = ((IEnumSlot<East.Mode>)value).Read((East.Mode)x);
        int west = ((IEnumSlot<West.Mode>)value).Read((West.Mode)east);
        int number = ((IEnumSlot<int>)value).Read(west);
        return ((IEnumSlot<East.Mode>)value).Read((East.Mode)(number + east));
    }

    public static int Combined(int x)
    {
        var receiver = new RawReceiver();
        int a = ((IRawResult<int>)receiver).Read((uint)x);
        int b = ((IRawInput<bool>)receiver).Read(((IRawResult<bool>)receiver).Read((uint)x));
        int c = ((IEnumInput<int>)receiver).Read(((IEnumResult<uint>)receiver).Read((uint)x));
        int d = ((IRawInput<int>)receiver).Read(a + b - c);
        return ((IRawResult<int>)receiver).Read((uint)d);
    }
}
