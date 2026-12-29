using System;

// This target lives in the extension assembly. The caller inspects both
// writes after the arithmetic fault unwinds these two managed frames.
public static class ExchangeBridge
{
    public static int ExchangeAndDivide<T>(scoped ref T left, scoped ref T right, int divisor) where T : struct
    {
        left.Exchange(ref right);
        return 41 / divisor;
    }
}
