// Compile the same declarations into two independently named assemblies.
namespace Twins;

public struct Cell<T> {
    public int First;
    public int Second;
}

public struct Plain {
    public int Value;
}

public static class Access {
    private static ref int Project<T>(ref Cell<T> value) => ref value.Second;
    public static ref int Relay<T>(ref Cell<T> value) => ref Project(ref value);
}
