public partial struct Meter
{
    public int Writes;
    public partial Meter();
    public partial Meter(int seed);
    public partial int Level { get; set; }
    public partial int this[int index] { get; set; }
}

public partial struct Meter
{
    public partial Meter()
    {
        this = default;
        Level = 3;
    }

    public partial Meter(int seed) : this() => Level += seed;

    public partial int Level
    {
        get => field;
        set
        {
            field = value < 0 ? value * 2 : checked(value + 1);
            Writes++;
        }
    }

    public partial int this[int index]
    {
        get => Level + index;
        set => Level = value - index;
    }

    public void operator +=(int amount) => Level += amount;
}
