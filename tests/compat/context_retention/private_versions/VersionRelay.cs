public sealed class Tag : IVersionMarker {}

#if MIDDLE
public static class Bridge
{
    public static int Run(int value) => Service.Mix(value) ^ 4;
}
#else
public static class Relay
{
    public static int Run(int value) => Service.Mix(value);
    public static int Chain(int value) => Bridge.Run(value);
}
#endif
