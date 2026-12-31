namespace Nova.Tests;

public static class StringCases
{
    // Seven UTF-16 code units, including NUL, a surrogate pair, and an
    // unpaired surrogate. No UTF-8 conversion can preserve this sequence.
    public static int Length(int choose)
    {
        string value = choose == 0 ? "" : Text;
        System.GC.Collect();
        return value.Length;
    }

    private const string Text = "\u732b\0\u00e9A\ud83d\udc0d\ud800";

    public static int First(int _) => Text[0];
    public static int Embedded(int _) => Text[1];
    public static int Last(int _) => Text[6];
    public static int Past(int _) => Text[7];
    public static int Negative(int _) => Text[-1];
    public static int TwoSources(int choose) => choose == 0 ? Text[0] : ""[0];

    public static int Character(int index)
    {
        string value = Text;
        System.GC.Collect();
        return value[index];
    }
}

// Same spellings and widths do not grant access to String's payload.
public sealed class UserFields
{
    public readonly int _stringLength = 123;
    public char _firstChar = 'X';
}
