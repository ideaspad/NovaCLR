public static class Rules
{
#if MOVE
    public static int Armor(int p) => p - 3;
#endif
    public static int Tick(int p) => Damage(p) + 1;
#if MULTIPLY
    public static int Damage(int p) => Armor(p * 3);
#elif REBIND
    public static int Damage(int p) => Other(p * 2);
#else
    public static int Damage(int p) => Armor(p * 2);
#endif
#if REBIND
    public static int Other(int p) => p + 7;
#endif
#if !MOVE
    public static int Armor(int p) => p - 3;
#endif
#if !REBIND
    public static int Other(int p) => p + 7;
#endif
}
