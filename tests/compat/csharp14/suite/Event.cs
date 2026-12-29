using System;

public sealed partial class Source
{
    public partial event Action Changed;
}

public sealed partial class Source
{
    private Action? listener;
    public int Adds;
    public int Removes;
    public int Hits;

    public partial event Action Changed
    {
        add { Adds++; listener += value; }
        remove { Removes++; listener -= value; }
    }

    public void Raise() => listener?.Invoke();
    public void OnChanged() => Hits++;
}

public static partial class Language14
{
    public static int PartialEvent()
    {
        var source = new Source();
        source.Changed += source.OnChanged;
        source.Raise();
        source.Changed -= source.OnChanged;
        source.Raise();
        return source.Adds * 100 + source.Removes * 10 + source.Hits;
    }
}
