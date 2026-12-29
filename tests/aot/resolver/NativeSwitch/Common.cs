public static class Common
{
    public static nuint Pick(nuint key, int x, bool flip)
    {
        nuint value;
        switch (key)
        {
            case 0:
            case 3: value = Tail.Step((uint)x, key, flip); break;
            case 1: value = Tail.Step(key, (uint)x, !flip); break;
            case 2: value = Tail.Step(~key, (uint)x, flip); break;
            case 4: value = Tail.Step((uint)~x, key, false); break;
            default: value = Tail.Step(key, (uint)~x, flip); break;
        }
        return value > key ? value : ~value;
    }

    public static nint Mix(nint key, long bits, bool flip)
    {
        for (int i = 0; i < 2; ++i)
        {
            switch (key)
            {
                case 0:
                case 3: bits = Tail.Shift(key, bits, flip); break;
                case 1: bits = Tail.Shift(~key, bits, !flip); break;
                case 2: bits = Tail.Shift(key, ~bits, flip); break;
                case 4: bits = Tail.Shift((nint)bits, bits, true); break;
                default: bits = Tail.Shift(key, bits, bits < 0); break;
            }
            flip = (ulong)bits < (ulong)key;
            key = (nint)(bits >> 32);
        }
        return (nint)bits;
    }

    public static nuint Ratio(int x, int y) => Tail.Divide(x, y);
}
