namespace Remote;

public class Kernel
{
    public int Seed;

    public Kernel(int x) => Seed = x + 3;

    public virtual int Score(int x) => Seed + x;
    public virtual int Score(long x) => Seed + (int)x + 61;

    public uint Unsigned(uint x) => x;

    public int Probe(int x) => Relay(x + 2) - Score(x);
    public virtual int Relay(int x) => Score(x ^ 9) + Seed;
}

public class Hot : Kernel
{
    public Hot(int x) : base(x + 2) { }

    public override int Score(int x) => base.Score(x + 5) ^ 7;
    public override int Relay(int x) => base.Relay(x - 4) + 53;
}

public class Shadow : Hot
{
    public Shadow(int x) : base(x + 17) { }

    public new virtual int Score(int x) => x ^ (Seed - 11);
    public int ProbeNew(int x) => Score(x) - Probe(x);
}

public sealed class Frozen : Hot
{
    public Frozen(int x) : base(x) { }

    public sealed override int Score(int x) => x + 101;
}

public abstract class TaskBase
{
    public int Amount;

    protected TaskBase(int x) => Amount = x + 39;

    public abstract int Change(int x);

    public int Walk(int x) => Change(x + 21) - Change(Amount);
}

public sealed class RemoteTask : TaskBase
{
    public RemoteTask(int x) : base(x) { }

    public override int Change(int x) => x ^ Amount;
}
