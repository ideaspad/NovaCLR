public sealed class Remote : Shared.Parent<int> {}
public sealed class RemoteGeneric<T> : Shared.Parent<T> {}

public sealed class Shadow : Shared.Parent<int>
{
    public new int Pass(int item) => item + 1;
}
public sealed class Overload : Shared.Parent<int>
{
    public string Pass(string item) => item;
}
public sealed class Deep : Shared.Parent<string> {}
public sealed class Straight : Shared.Plain {}
public sealed class Map<T, U> : Shared.Pair<U, T> {}
