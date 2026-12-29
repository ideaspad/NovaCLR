using L = Left.State;
using R = Right.State;

public static class Guest
{
    public static int Plain(int n) => n * 2 + 1;
    public static int LeftType(int n) => Left.After.Snapshot;
    public static int RightType(int n) => Right.After.Snapshot;

    public static int ReadLeft(int n) =>
        L.Stage * 1000000 + L.Snapshot * 100 + L.Attempts * 10 + L.Calls;

    public static int ReadRight(int n) =>
        R.Stage * 1000000 + R.Snapshot * 100 + R.Attempts * 10 + R.Calls;

    public static int EditLeft(int n) => L.Stage += n;
    public static int EditRight(int n) => R.Stage += n;
}
