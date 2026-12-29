namespace Sample;

public static class Bridge
{
    public static int Read(Family.Tag value) => 17;
    public static Family.Tag Create() => new();
    public static int Count(Family.Tag[,] values) => values.Length;
    public static int Inspect(ref Family.Tag value) => 41;
    public static int Unwrap(Family.Box<Family.Tag> value) => 72;
    public static unsafe int Inspect(delegate* managed<Family.Tag, int> callback) => 28;
    public static int Read(int value) => value + 1;
}

public static class Remote<T>
{
    public static T Relay(T value) => value;
}
