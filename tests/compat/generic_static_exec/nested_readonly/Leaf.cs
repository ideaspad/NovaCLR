namespace Chain;

public class Box
{
    static Box() { Ledger.Enclosing += 1000; }

    public class Next : Bridge.Step
    {
        public static readonly int Fork;

        static Next()
        {
            Ledger.Sequence = Ledger.Sequence * 10 + 7;
            Fork = 701;
        }
    }

    public sealed class End : Next
    {
        public static readonly int Total;
        public static readonly string Text;
#if !MOVED
        public static readonly int Shared;
        public static readonly int Level;
#endif
        static End()
        {
            Ledger.Sequence = Ledger.Sequence * 10 + 4;
            Total = Score + 19;
            Text = Alias;
#if !MOVED
            Shared = 409;
            Level = 509;
#endif
            Ledger.Sequence = Ledger.Sequence * 10 + 5;
        }
    }

    public sealed class Cold : Bridge.Step
    {
        public static readonly int Value;

        static Cold()
        {
            Ledger.Sequence = Ledger.Sequence * 10 + 8;
            Value = 181;
        }
    }

    public sealed class Lazy : Bridge.Step
    {
        public static readonly int Tag = Init();

        private static int Init()
        {
            ++Ledger.LazyRuns;
            return 907;
        }

        public static int Ping(int x) => unchecked(x + 3);
    }

    public sealed class FailingEnd : Bridge.FailingStep
    {
        public static readonly int Top;
        public static readonly int Sibling;

        static FailingEnd()
        {
            ++Ledger.LeafFaults;
            Top = Mid + 20;
            Sibling = Top + 1;
        }
    }
}
