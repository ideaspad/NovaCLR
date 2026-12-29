using System;

namespace Setup;

public static class Counts
{
    public static int Read, Write, Constant, Failed, Delayed, Shared;
}

public static class ReadFirst
{
    private static int number;
    static ReadFirst()
    {
        Counts.Read++;
        number = 19;
    }

    public static int Number
    {
        get { return number + 2; }
        set { number = value * 3; }
    }
}

public static class WriteFirst
{
    private static int number;
    static WriteFirst()
    {
        Counts.Write++;
        number = 23;
    }

    public static int Number
    {
        get { return number; }
        set { number += value; }
    }
}

public static class Constant
{
    static Constant() { Counts.Constant++; }
    public static int Number => 31;
}

public static class Deferred
{
    private static int number = Initialize();
    private static int Initialize()
    {
        Counts.Delayed++;
        return 53;
    }
    public static int Literal => 7;
    public static int Value => number;
}

public static class Broken
{
    static Broken()
    {
        Counts.Failed++;
        throw new FormatException("seed");
    }

    public static int Number
    {
        get { return 1; }
        set { throw new ArgumentException("unreached"); }
    }
}

public sealed class Bridge
{
    public decimal Balance;
    public static int Published;

    static Bridge()
    {
        Counts.Shared++;
        Published = 90;
    }

    public static int Number
    {
        get { return Published + 7; }
        set { Published = value - 7; }
    }
}
