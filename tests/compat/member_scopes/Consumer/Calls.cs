namespace Sample;

public static class Calls
{
    public static int Count(Family.Tag[,] values) => Bridge.Count(values);
    public static int Read(Family.Tag value) => Bridge.Read(value);
    public static Family.Tag Create() => Bridge.Create();
    public static int Unwrap(Family.Box<Family.Tag> value) => Bridge.Unwrap(value);
    public static int Inspect(ref Family.Tag value) => Bridge.Inspect(ref value);
    public static unsafe int Inspect(delegate* managed<Family.Tag, int> callback) => Bridge.Inspect(callback);
    public static int Read(int value) => Bridge.Read(value);
    public static int Echo(int value) => Local<int>.Echo(value);
    public static Family.Tag Relay(Family.Tag value) => Remote<Family.Tag>.Relay(value);
}

public static class Local<T>
{
    public static T Echo(T value) => value;
}
