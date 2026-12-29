namespace Models;

public class Root
{
    public readonly int Seed;
    public int Value;
    public bool Flag;
    public short Code;
    public long Wide;
    public double Price;
    public float Delta;
    public object? Link;

    public Root(int seed)
    {
        Seed = seed;
        Flag = seed < 0;
        Code = (short)(seed + 32767);
        Wide = ((long)seed << 32) | 37L;
        Value = seed + 1;
        Price = seed + 0.25;
        Delta = (float)(seed - 0.5);
    }

    public int Read() => Seed ^ Value ^ Code;
    public int Divide(int input) => Value / input;

    public void Write(int input)
    {
        Value = input + 3;
        Flag = !Flag;
        Code = (short)input;
    }
}

public class Branch : Root
{
    public new byte Code;
    public new int Value;
    public new object? Link;

    protected Branch(int input, int delta) : base(input + delta)
    {
        Value = input - delta;
        Code = (byte)(input + 255);
    }

    public Branch(int input) : this(input, 7)
    {
    }
    public int Sum() => Value + base.Value + Code;
}
