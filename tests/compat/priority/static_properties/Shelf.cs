using System;

namespace Remote;

public static class Shelf
{
    private static int stored;
    public static int Number
    {
        get { return stored + 2; }
        set { stored = value * 3; }
    }

    public static string Title { get; set; }

    public static int Published;
    public static int Shared
    {
        get { return Published + 5; }
        set { Published = value - 5; }
    }

    public static int Restricted { get; private set; }

    public static int Fault
    {
        get { throw new FormatException("get"); }
        set
        {
            if (value == 0) throw new ArgumentException("set");
            stored = value;
        }
    }
}
