using System;
using System.Runtime.CompilerServices;
namespace EnumBoxes;

public static class Cases
{
    private enum E0 : sbyte { First = -111, Second = 17 }
    private enum E1 : byte { First = 145, Second = 17 }
    private enum E2 : short { First = -32751, Second = 17 }
    private enum E3 : ushort { First = 32785, Second = 17 }
    private enum E4 : int { First = -2147483631, Second = 17 }
    private enum E5 : uint { First = 2147483665U, Second = 17 }
    private enum E6 : long { First = -9223372036854775791L, Second = 17 }
    private enum E7 : ulong { First = 9223372036854775825UL, Second = 17 }

    public static int Equal0() => ((object)E0.First).Equals(E0.First) ? 1 : 0;
    public static int Different0() => ((object)E0.Second).Equals(E0.First) ? 1 : 0;
    public static int Equal1() => ((object)E1.First).Equals(E1.First) ? 1 : 0;
    public static int Different1() => ((object)E1.Second).Equals(E1.First) ? 1 : 0;
    public static int Equal2() => ((object)E2.First).Equals(E2.First) ? 1 : 0;
    public static int Different2() => ((object)E2.Second).Equals(E2.First) ? 1 : 0;
    public static int Equal3() => ((object)E3.First).Equals(E3.First) ? 1 : 0;
    public static int Different3() => ((object)E3.Second).Equals(E3.First) ? 1 : 0;
    public static int Equal4() => ((object)E4.First).Equals(E4.First) ? 1 : 0;
    public static int Different4() => ((object)E4.Second).Equals(E4.First) ? 1 : 0;
    public static int Equal5() => ((object)E5.First).Equals(E5.First) ? 1 : 0;
    public static int Different5() => ((object)E5.Second).Equals(E5.First) ? 1 : 0;
    public static int Equal6() => ((object)E6.First).Equals(E6.First) ? 1 : 0;
    public static int Different6() => ((object)E6.Second).Equals(E6.First) ? 1 : 0;
    public static int Equal7() => ((object)E7.First).Equals(E7.First) ? 1 : 0;
    public static int Different7() => ((object)E7.Second).Equals(E7.First) ? 1 : 0;

    public static int Identity()
    {
        object e = E0.First;
        return e.Equals(e) ? 1 : 0;
    }
    public static int Unrelated() => ((object)E1.First).Equals(E3.First) ? 1 : 0;
    public static int DifferentEnum() => ((object)E3.Second).Equals(E2.Second) ? 1 : 0;
    private enum Peer { Second = 17 }
    private sealed class RawData { public byte Data = 3; }
    public static int PeerType() => ((object)E4.Second).Equals(Peer.Second) ? 1 : 0;
    public static int Null() => ((object)E7.Second).Equals(null) ? 1 : 0;
    public static int UnboxedInteger() => ((object)E4.Second).Equals(17) ? 1 : 0;

    public static int Fabricated() => Unsafe.As<RawData>((object)E4.Second).Data;
    public static int OtherBox() => Unsafe.As<RawData>((object)17).Data;
    public static int Forced()
    {
        byte x = 3;
        return (int)Unsafe.As<byte, uint>(ref x);
    }

    public static int Contains0() => E0.First.HasFlag(E0.Second) ? 1 : 0;
    public static int Missing0() => E0.Second.HasFlag(E0.First) ? 1 : 0;
    public static int Contains1() => E1.First.HasFlag(E1.Second) ? 1 : 0;
    public static int Missing1() => E1.Second.HasFlag(E1.First) ? 1 : 0;
    public static int Contains2() => E2.First.HasFlag(E2.Second) ? 1 : 0;
    public static int Missing2() => E2.Second.HasFlag(E2.First) ? 1 : 0;
    public static int Contains3() => E3.First.HasFlag(E3.Second) ? 1 : 0;
    public static int Missing3() => E3.Second.HasFlag(E3.First) ? 1 : 0;
    public static int Contains4() => E4.First.HasFlag(E4.Second) ? 1 : 0;
    public static int Missing4() => E4.Second.HasFlag(E4.First) ? 1 : 0;
    public static int Contains5() => E5.First.HasFlag(E5.Second) ? 1 : 0;
    public static int Missing5() => E5.Second.HasFlag(E5.First) ? 1 : 0;
    public static int Contains6() => E6.First.HasFlag(E6.Second) ? 1 : 0;
    public static int Missing6() => E6.Second.HasFlag(E6.First) ? 1 : 0;
    public static int Contains7() => E7.First.HasFlag(E7.Second) ? 1 : 0;
    public static int Missing7() => E7.Second.HasFlag(E7.First) ? 1 : 0;
    public static int EmptyMask() => E7.Second.HasFlag((E7)0) ? 1 : 0;
    private static object Maybe(E2? value) => value;
    public static int NullableEmpty() => Maybe(null) == null ? 1 : 0;
    public static int NullablePresent() => Maybe(E2.First) != null ? 1 : 0;
    public static int WrongFlag() => E4.First.HasFlag(Peer.Second) ? 1 : 0;
    public static int NullableFlag() => E3.First.HasFlag((E3?)E3.Second) ? 1 : 0;
    public static int MissingFlag() => E6.First.HasFlag((E6?)null) ? 1 : 0;

    public static int Hash() => ((object)E4.First).GetHashCode();
    public static int Flag() => E7.Second.HasFlag(E7.Second) ? 1 : 0;
    public static int Text() => E4.Second.ToString().Length;
}

