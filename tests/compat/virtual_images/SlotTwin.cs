namespace Remote;

public class Kernel
{
    public int Seed;

    public Kernel(int x) => Seed = x - 17;

    public virtual int Score(int x) => Seed ^ x;
    public virtual int Score(long x) => Seed - (int)x - 13;

    public int Probe(int x) => Relay(x - 2) + Score(x);
    public virtual int Relay(int x) => Score(x ^ 23) - Seed;
}
