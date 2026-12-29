public sealed class Score
{
    public int Value;
    public void operator +=(int amount) => Value += amount * 2;
    public void operator ++() => Value += 3;
    public void operator --() => Value -= 2;
}

public static partial class Language14
{
    public static int CompoundAssignment()
    {
        var score = new Score { Value = 1 };
        var alias = score;
        score += 4;
        return alias.Value;
    }

    public static int Increment()
    {
        var score = new Score { Value = 2 };
        var alias = score;
        score++;
        int first = alias.Value;
        --score;
        return first * 10 + alias.Value;
    }
}
