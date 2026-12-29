using System;
using Word = System.Int16;

public static class WordCases
{
    private delegate void Update(scoped ref Word value, in Word next, out Word old);

    public static int Replace(int x)
    {
        Word n = unchecked((Word)(x + 127)), next = unchecked((Word)(x + 2));
        int old = unchecked((int)n.Replace(in next));
        return unchecked((int)n * 17 + old);
    }

    public static int Exchange(int x)
    {
        Word n = unchecked((Word)(x - 32769)), next = unchecked((Word)(x + 5));
        n.Exchange(ref next);
        return unchecked((int)n * 31 + (int)next);
    }

    public static int Take(int x)
    {
        Word n = unchecked((Word)(x + 255));
        Word previous = n.Take();
        return unchecked((int)n * 37 + (int)previous);
    }

    public static int Copy(int x)
    {
        Word n = unchecked((Word)(x + 257));
        n.Copy(out var copy);
        return unchecked((int)copy);
    }

    public static int Relay(int x)
    {
        Word n = unchecked((Word)(x + 5)), next = unchecked((Word)(x - 12));
        BorrowExtensions.Relay(ref n, in next, out var previous);
        return unchecked((int)n + 39 * (int)previous);
    }

    public static int ThroughLambda(int x)
    {
        Update apply = (scoped ref n, in next, out old) => BorrowExtensions.Relay(ref n, in next, out old);
        Word n = unchecked((Word)(x + 13)), next = Word.EmptySlot;
        apply(ref n, in next, out var previous);
        return unchecked((int)n + 71 * (int)previous);
    }

    public static int Alias(int x)
    {
        Word n = unchecked((Word)(x - 32767));
        BorrowExtensions.Relay(ref n, in n, out var previous);
        return unchecked((int)n + 7 * (int)previous);
    }

    public static int Resume(int x)
    {
        Word n = unchecked((Word)(x + 255)), next = unchecked((Word)(x - 1));
        try
        {
            BorrowExtensions.ExchangeAndThrow(ref n, ref next);
            return 99;
        }
        catch (InvalidOperationException)
        {
            var previous = n.Take();
            return unchecked(3 * (int)previous + 7 * (int)n + 13 * (int)next);
        }
    }

    public static int DirectionControl(int x)
    {
        Word n = unchecked((Word)x);
        BorrowExtensions.InOnly(ref n);
        return unchecked((int)n);
    }

    public static int ReadOnly(int x)
    {
        Word n = unchecked((Word)(x + 129));
        return unchecked((int)BorrowExtensions.Observe(in n));
    }

    public static int Property(int x)
    {
        Word n = Word.EmptySlot;
        return unchecked((int)n + x);
    }
}
