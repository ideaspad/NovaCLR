using System;

namespace Remote;

public class Record
{
    public string Text;
    public int Mark;
    public object Token;

    public virtual string Title
    {
        get { Mark += 3; return Text; }
        set { Mark = 2; Text = value; }
    }

    public virtual string this[int index]
    {
        get { Mark += index * 3; return Text; }
        set { Text = value; Mark = index * 5; }
    }

    public object Payload
    {
        get => Token;
        set => Token = value;
    }

    public int Restricted { get; private set; }
}

public sealed class Replica : Record
{
    public override string Title
    {
        get { Mark += 11; return Text; }
        set { Mark = 7; Text = value; }
    }

    public override string this[int index]
    {
        get { Mark += index * 13; return Text; }
        set { Text = value; Mark = index * 17; }
    }
}

public sealed class Fault
{
    public int Mark;
    public string Text
    {
        get { Mark += 19; throw new FormatException("remote read"); }
        set { Mark += 23; throw new ArgumentException("remote write"); }
    }
}

public class Parent
{
    public int Mark;
    public int Signal
    {
        get
        {
            try { throw null; }
            finally { Mark = 6; }
        }
    }
}

public sealed class First : Parent { }
public sealed class Second : Parent { }

public sealed class Scale
{
    public int Mark;
    public string Text;
    public string this[int key, int scale = 5]
    {
        get
        {
            if (key < 0) throw new InvalidOperationException("index");
            Mark += key + scale;
            return Text;
        }
        set { Mark = key * scale; Text = value; }
    }
}
