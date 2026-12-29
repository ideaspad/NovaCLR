namespace Chain;

public class Bridge
{
    static Bridge() { Ledger.Enclosing += 100; }

    public class Step : Frame.Group.Base
    {
        public static readonly int Score;
        public static readonly string Alias;
#if MOVED
        public static readonly int Level;
#endif
        static Step()
        {
            Ledger.Sequence = Ledger.Sequence * 10 + 2;
            Score = Number + 11;
            Alias = Label;
#if MOVED
            Level = 209;
#endif
            Ledger.Sequence = Ledger.Sequence * 10 + 3;
        }
    }

    public class FailingStep : Frame.Group.Failing
    {
        public static readonly int Mid;

        static FailingStep()
        {
            ++Ledger.MiddleFaults;
            Mid = First + 10;
        }
    }
}
