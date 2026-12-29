public static class Common
{
    public static uint Pick(uint key, int x, bool flip)
    {
        uint value;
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

    public static long Mix(uint key, long bits, bool flip)
    {
        for (int i = 0; i < 2; ++i)
        {
            switch (key)
            {
                case 0:
                case 3: bits = Tail.Shift(key, bits, flip); break;
                case 1: bits = Tail.Shift(~key, bits, !flip); break;
                case 2: bits = Tail.Shift(key, ~bits, flip); break;
                case 4: bits = Tail.Shift((uint)bits, bits, true); break;
                default: bits = Tail.Shift(key, bits, bits < 0); break;
            }
            flip = (ulong)bits < key;
            key = (uint)(bits >> 32);
        }
        return bits;
    }

    public static uint Ratio(int x, int y) => Tail.Divide(x, y);
}
