namespace Remote;

public class Grid
{
    public string Seen;
    public int Data;
    public int Calls;

    public virtual int this[string key, int position]
    {
        get { Seen = key; Calls++; return Data + position; }
        set { Seen = key; Calls++; Data = value + position * 2; }
    }
}

public sealed class Mirror : Grid
{
    public override int this[string key, int position]
    {
        get { Seen = key; Calls++; return Data - position; }
        set { Seen = key; Calls++; Data = value + position * 5; }
    }
}

public sealed class Labels
{
    public string Seen;
    public string Text;

    public string this[int position, string key = "amber"]
    {
        get { Seen = key; return Text; }
        set { Seen = key; Text = value; }
    }
}
