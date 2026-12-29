using System;
using System.Runtime.InteropServices;
using System.Runtime.CompilerServices;

namespace Domains;

public sealed class Catalog
{
#if EAST
    private const int Number = -41;
    private const decimal Amount = -19.25m;
    private const long Ticks = 638999812345678901L;
    private const string Word = "é东";
#else
    private const int Number = 173;
    private const decimal Amount = 12.50m;
    private const long Ticks = 3155378975999999999L;
    private const string Word = "é西";
#endif
    public static int Fold(int amount = Number) => amount;
    public static void Mixed(int first = Number, string label = Word, bool flag = true, object? absent = null) { }
    public Catalog(int seed = Number) { }
    public void Plain(string text = Word) { }
    public static void Missing(int required, [Optional] int extra) { }
    public static void Reference(ref int original, out long copy) { copy = original; }
    public static void Values(
        [Optional, DefaultParameterValue(Number)] object number,
        [Optional, DefaultParameterValue(Word)] object label,
        [Optional, DefaultParameterValue(false)] object flag,
        [Optional, DefaultParameterValue(Ticks)] object ticks) { }
    public static void Price(decimal amount = Amount) { }
    public static void Stamp([Optional, DateTimeConstant(Ticks)] DateTime stamp) { }
}
