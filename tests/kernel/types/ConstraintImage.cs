// Each interface uses a legal rectangular array, outside the current closed
// signature subset. Both images give it the same TypeSpec token.
#if PROVIDER
public interface RemoteTag<T> {}
public struct Remote : RemoteTag<int[,]>
{
    public int Value;
}
#else
public interface LocalTag<T> {}
public struct Local : LocalTag<int[,]>
{
    public int Value;
}

public static class ConstraintImage
{
    public static int ViaRemote(int x)
    {
        Remote item = default;
        item.Value = x;
        return item.Value + 1;
    }

    public static int ViaLocal(int x)
    {
        Local item = default;
        item.Value = x;
        return item.Value + 2;
    }

    public static int Plain(int x) => x + 3;
}
#endif
