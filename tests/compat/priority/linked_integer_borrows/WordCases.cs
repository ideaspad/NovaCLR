using System;
using Word = System.UInt32;

public static class WordCases
{
    private delegate void Move(scoped ref Word item, in Word next, out Word previous);

    public static int Replace(int x)
    {
        Word n = unchecked((Word)(x - 11)), next = unchecked((Word)(x + 129));
        var before = n.Replace(in next);
        n.Copy(out var copy);
        var after = n.Take();
        return unchecked(3 * (int)before + 5 * (int)copy + 7 * (int)after + 11 * (int)n);
    }

    public static int Property(int x)
    {
        Word n = Word.EmptySlot;
        return unchecked((int)n + x);
    }

    public static int Alias(int x)
    {
        Word n = unchecked((Word)(x + 32768));
        BorrowExtensions.Relay(ref n, in n, out var prior);
        return unchecked((int)BorrowExtensions.Observe(in n) * 17 + (int)prior);
    }

    public static int ThroughLambda(int x)
    {
        Move apply = (scoped ref n, in next, out old) => BorrowExtensions.Relay(ref n, in next, out old);
        Word n = Word.EmptySlot, next = unchecked((Word)(x - 255));
        apply(ref n, in next, out var previous);
        return unchecked((int)n * 13 + (int)previous);
    }

    public static int ThroughCaller(int x)
    {
        Word n = unchecked((Word)(x + 257)), next = unchecked((Word)(x - 5));
        LocalBridge.Forward(ref n, in next, out var previous);
        return unchecked((int)n + 31 * (int)previous);
    }

    public static int Resume(int x)
    {
        Word n = unchecked((Word)(x + 1)), next = unchecked((Word)(x - 32769));
        try
        {
            return ExchangeBridge.ExchangeAndDivide(ref n, ref next, x - x);
        }
        catch (DivideByZeroException)
        {
            return unchecked((int)n.Take() + 3 * (int)next + 7 * (int)n);
        }
    }

    public static int DirectionControl(int x)
    {
        Word n = unchecked((Word)x);
        BorrowExtensions.InOnly(ref n);
        return unchecked((int)n);
    }
}
