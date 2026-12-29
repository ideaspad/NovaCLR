namespace Remote;

public static class Events
{
    public static int Runs, Attempts;
}

public static class Cell<T>
{
    private static int number;
    public static T Payload { get; set; }
    public static int Direct;
    static Cell()
    {
        Events.Runs++;
        number = Events.Runs * 10;
        Direct = number + 1;
    }

    public static int Number
    {
        get { return number; }
        set { number = value + 3; }
    }

    public static int Stamp => Direct;
}

public static class Slot<T>
{
    public static T Value { get; set; }
}


public static class Retry<T>
{
    static Retry()
    {
        Events.Attempts++;
        if (Events.Attempts == 1) throw new System.FormatException("first");
    }

    public static int Number => 61;
}
