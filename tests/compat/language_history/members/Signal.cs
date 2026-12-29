public delegate int Adjustment(int value);

public partial struct Signal
{
    private Adjustment listeners;
    public partial event Adjustment Changed;
    public int Apply(int input) => listeners == null ? -1 : listeners(input);
}

public partial struct Signal
{
    public partial event Adjustment Changed
    {
        add => listeners += value;
        remove => listeners -= value;
    }
}

public static partial class Language14
{
    private static int Twice(int x) => x * 2;
    private static int AddTen(int x) => x + 10;

    public static int EventCopy()
    {
        Signal state = default;
        state.Changed += Twice;
        var copy = state;
        state.Changed += AddTen;
        int last = state.Apply(3);
        state.Changed -= AddTen;
        int kept = state.Apply(3);
        copy.Changed -= Twice;
        return last * 100 + kept * 10 + copy.Apply(3);
    }
}
