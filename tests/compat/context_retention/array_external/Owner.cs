using System;

namespace Contracts;

public sealed class Marker { }
public sealed class Other { }
public interface IFlag { }

public static class Provider
{
    public static int Warm(int x) => Array.Empty<Marker>().Length ^ x;
    public static int OtherWarm(int x) => Array.Empty<Other>().Length ^ x;
    public static int FlagWarm(int x) => Array.Empty<IFlag>().Length ^ x;
    public static object[] Values() => Array.Empty<Marker>();
}
