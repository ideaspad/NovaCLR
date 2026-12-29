namespace Other;

public sealed class Remote
{
    public string Seen;
    public int this[int number] => number + 23;
    public int this[string word] { get { Seen = word; return 37; } }
    public int this[string word, int number] { get { Seen = word; return number + 43; } }
}

public sealed class Conflict
{
    public int this[object key, int position] => 1;
    public int this[int key, object position] => 2;
}

public sealed class Measures
{
    private int total;
    public int this[int offset]
    {
        get { return total + offset; }
        set { total = value * 2 + offset; }
    }
    private int this[string name] => 91;
    public int Total => total;
}
