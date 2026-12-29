namespace Linked;

public static class Gate
{
    public static int Across(int x) => Bridge.Across(x);
    public static int Foreign(int x) => Bridge.Foreign(x);
    public static int ReturnPath(int x) => Bridge.ReturnPath(x);
    public static int ForwardSame(int x) => Bridge.ForwardSame(x);
    public static int ForwardMixed(int x) => Bridge.ForwardMixed(x);
    public static int ForwardAlias(int x) => Bridge.ForwardAlias(x);
    public static int Inherited(int x) => Bridge.Inherited(x);
    public static int Different(int x) => Bridge.Different(x);
    public static int Dropped(int x) => Bridge.Dropped(x);
}
