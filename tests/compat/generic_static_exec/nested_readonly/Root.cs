namespace Chain;

public static class Ledger
{
    public static int Sequence;
    public static int Enclosing;
    public static int LazyRuns;
    public static int Divisor;
    public static int RootFaults;
    public static int MiddleFaults;
    public static int LeafFaults;
    public static int LazyFaults;
}

public class Frame
{
    static Frame() { Ledger.Enclosing += 1; }

    public class Group
    {
        static Group() { Ledger.Enclosing += 10; }

        public class Base
        {
            public static readonly int Number;
            public static readonly string Label;
#if MOVED
            public static readonly int Shared;
#endif
            static Base()
            {
                Ledger.Sequence = Ledger.Sequence * 10 + 1;
                Number = 101;
                Label = new string('R', 4);
#if MOVED
                Shared = 109;
#endif
            }
        }

        public class Failing
        {
            public static readonly int First;
            public static readonly int Second;

            static Failing()
            {
                ++Ledger.RootFaults;
                First = 84 / Ledger.Divisor;
                Second = First + 5;
            }
        }

        public sealed class LazyFail
        {
            public static readonly int Alpha = Build();
            public static readonly int Beta = 17;

            private static int Build()
            {
                ++Ledger.LazyFaults;
                return 96 / Ledger.Divisor;
            }

            public static int Ping(int x) => unchecked(x + 7);
        }
    }
}

public class Twin
{
    public class Group
    {
        public class Base
        {
            public static readonly int Number;

            static Base()
            {
                Ledger.Sequence = Ledger.Sequence * 10 + 6;
                Number = 607;
            }
        }
    }
}
