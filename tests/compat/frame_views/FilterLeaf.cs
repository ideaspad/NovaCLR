namespace Borrow;

public static class FilterLeaf
{
    public static int Divide(int x) => 53 / x;
    public static int Sample(int x) => unchecked(37 * x + 11);
    public static int Dispatch(System.Func<int, int> callback, int x) => callback(x);
}
